// Pictures and materials of a glTF file.

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/ktx2_image.hpp"
#include "core/safe_path.hpp"
#include "scene/gltf/extras_parser.hpp"
#include "scene/props.hpp"
#include "scene/property.hpp"
#include "scene/gltf/gltf_checks.hpp"
#include "scene/gltf/gltf_reader.hpp"

namespace redgem {
namespace {

// The file kind each image's mime type names (the decoder's hint); PNG for any other.
struct ImageKind {
  const char* mime_type;
  const char* extension;
};
constexpr ImageKind kImageKinds[] = {{"image/jpeg", ".jpg"}, {"image/webp", ".webp"}, {"image/ktx2", ".ktx2"}};
constexpr const char* kPngExtension = ".png";
const char* image_extension(const cgltf_image& image) {
  const std::string mime = text_or(image.mime_type, "");
  for (const ImageKind& kind : kImageKinds) {
    if (mime == kind.mime_type) return kind.extension;
  }
  return kPngExtension;
}
bool has_basisu_image(const cgltf_texture& texture) { return texture.has_basisu && texture.basisu_image != nullptr; }
bool has_webp_image(const cgltf_texture& texture) { return texture.has_webp && texture.webp_image != nullptr; }
// What a texture shows besides its KTX2 picture: its WebP one (EXT_texture_webp), or its plain one.
const cgltf_image* fallback_image(const cgltf_texture& texture) {
  if (has_webp_image(texture)) return texture.webp_image;
  return texture.image;
}

// Whether the scene's image `image` (a number, perhaps kNoIndex) holds a KTX2 picture the engine
// reads: one the transcoder takes, not only one whose header passes (newer Basis formats do).
bool readable_ktx2(const std::vector<ImageData>& images, int image) {
  if (!is_index_of(image, images.size())) return false;
  const ImageData& picture = images[static_cast<std::size_t>(image)];
  // Kept with the picture, so its upload transcodes from this opening, not a second one.
  return opened_ktx2(picture.ktx2_transcoder, picture.encoded.data(), picture.encoded.size()).readable();
}

// A texture shows its KTX2 picture (KHR_texture_basisu) when the engine reads it, or when it has
// nothing else to show; otherwise its fallback, as the extension asks of a reader that cannot.
bool shows_ktx2(const std::vector<ImageData>& images, int ktx2, const cgltf_texture& texture) {
  return readable_ktx2(images, ktx2) || fallback_image(texture) == nullptr;
}

// The fallback picture of `texture` that no material shows because the texture shows its KTX2
// one instead, as an image number; kNoIndex when there is none. A fallback another texture or
// material does show is not one, and neither is one whose KTX2 picture was refused: that texture
// shows its fallback, so a material using it shows the fallback too.
int unshown_fallback_of(const cgltf_texture& texture, const cgltf_data& data, const std::vector<ImageData>& images,
                        const std::vector<MaterialDesc>& materials) {
  if (!has_basisu_image(texture)) return kNoIndex;
  const int ktx2 = static_cast<int>(texture.basisu_image - data.images);
  if (!shows_ktx2(images, ktx2, texture)) return kNoIndex;
  const cgltf_image* fallback = fallback_image(texture);
  if (fallback == nullptr) return kNoIndex;
  const int image = static_cast<int>(fallback - data.images);
  if (image == ktx2 || !is_index_of(image, images.size())) return kNoIndex;
  return picture_shown(materials, image) ? kNoIndex : image;
}

// Marks each such fallback (ImageData::unshown_fallback), so it is not decoded, uploaded or
// counted as decoded memory.
void mark_unshown_fallbacks(const cgltf_data& data, std::vector<ImageData>& images,
                            const std::vector<MaterialDesc>& materials) {
  for (cgltf_size i = 0; i < data.textures_count; ++i) {
    const int image = unshown_fallback_of(data.textures[i], data, images, materials);
    if (image != kNoIndex) images[static_cast<std::size_t>(image)].unshown_fallback = true;
  }
}

std::vector<std::uint8_t> embedded_bytes(const cgltf_buffer_view& view) {
  const auto* bytes = static_cast<const std::uint8_t*>(cgltf_buffer_view_data(&view));
  if (bytes == nullptr) return {};
  return {bytes, bytes + view.size};
}

AlphaMode alpha_mode_of(cgltf_alpha_mode mode) {
  switch (mode) {
    case cgltf_alpha_mode_mask:
      return AlphaMode::Mask;
    case cgltf_alpha_mode_blend:
      return AlphaMode::Blend;
    default:
      return AlphaMode::Opaque;
  }
}

// Linear RGB, already multiplied by the emissive strength.
Vec3 emissive_of(const cgltf_material& material) {
  const float strength = material.has_emissive_strength ? material.emissive_strength.emissive_strength : 1.0f;
  return vec3_from(material.emissive_factor) * strength;
}

// What a material's custom properties say of how it is see-through.
bool dithered(const cgltf_material& material) {
  if (material.extras.data == nullptr) return false;
  const ExtrasParseResult parsed = parse_extras(material.extras.data);
  return get_string(parsed.properties, props::kTransparency).value_or("") == props::kDithered;
}

// What a material's custom properties say of whether it is lit as skin.
bool skin(const cgltf_material& material) {
  if (material.extras.data == nullptr) return false;
  const ExtrasParseResult parsed = parse_extras(material.extras.data);
  return get_string(parsed.properties, props::kShading).value_or("") == props::kSkin;
}

// Limits keep a malformed scatter from lighting skin past what any flesh spreads.
constexpr double kMostScatter = 10.0;

// What a material's custom properties say of how far light spreads in it as skin.
void read_scatter(const PropertyMap& properties, MaterialDesc& out) {
  const double said = get_number(properties, props::kScatter).value_or(out.scatter);
  if (std::isfinite(said)) out.scatter = static_cast<float>(std::clamp(said, 0.0, kMostScatter));
  const std::optional<Vec3> color = parse_hex_color(get_string(properties, props::kScatterColor).value_or(""));
  if (color) out.scatter_color = *color;
}

// Whether a custom property's number is the index of one of the file's `count` textures: a whole
// number in range.
bool names_texture(std::optional<double> said, cgltf_size count) {
  if (!said) return false;
  const bool whole = std::floor(*said) == *said;
  return whole && *said >= 0.0 && *said < static_cast<double>(count);
}

// What a material's custom properties say of whether it is foliage (nothing when they do not).
std::optional<bool> foliage(const cgltf_material& material) {
  if (material.extras.data == nullptr) return std::nullopt;
  return get_bool(parse_extras(material.extras.data).properties, props::kFoliage);
}

// What a material's custom properties say of the share of light it lets through as foliage: all
// of it when they do not.
float translucency(const cgltf_material& material) {
  constexpr float kAllThrough = 1.0f;
  if (material.extras.data == nullptr) return kAllThrough;
  const double said =
      get_number(parse_extras(material.extras.data).properties, props::kTranslucency).value_or(kAllThrough);
  return std::isfinite(said) ? static_cast<float>(std::clamp(said, 0.0, 1.0)) : kAllThrough;
}

// Whether a material's custom properties say `name` at all.
bool says(const cgltf_material& material, const char* name) {
  return material.extras.data != nullptr && parse_extras(material.extras.data).properties.count(name) > 0;
}

// A share from a file, within 0 to 1 (none when it is not a number).
float share_of(float said) { return std::isfinite(said) ? std::clamp(said, 0.0f, 1.0f) : 0.0f; }

// Limits also keep malformed custom properties from creating invalid shader arithmetic.
constexpr double kMaxWaveHeight = 10.0;
constexpr double kMinWavelength = 0.05;
constexpr double kMaxWavelength = 1000.0;
constexpr double kMaxWaveSpeed = 10.0;
constexpr double kMaxAbsorption = 10.0;  // inverse meters
constexpr double kMaxFoamWidth = 10.0;
constexpr double kMaxRefraction = 0.1;
constexpr double kMaxWhitecaps = 1.0;

float water_number(const PropertyMap& properties, const char* key, float fallback, double low, double high) {
  const double value = get_number(properties, key).value_or(fallback);
  return std::isfinite(value) ? static_cast<float>(std::clamp(value, low, high)) : fallback;
}

WaterDesc water_of(const cgltf_material& material) {
  WaterDesc water;
  if (material.extras.data == nullptr) return water;
  const PropertyMap properties = parse_extras(material.extras.data).properties;
  water.enabled = get_bool(properties, props::kWater).value_or(false);
  water.wave_height = water_number(properties, props::kWaveHeight, water.wave_height, 0.0, kMaxWaveHeight);
  water.wavelength = water_number(properties, props::kWavelength, water.wavelength, kMinWavelength, kMaxWavelength);
  water.speed = water_number(properties, props::kWaveSpeed, water.speed, 0.0, kMaxWaveSpeed);
  water.foam_width = water_number(properties, props::kFoamWidth, water.foam_width, 0.0, kMaxFoamWidth);
  water.refraction = water_number(properties, props::kRefraction, water.refraction, 0.0, kMaxRefraction);
  water.whitecaps = water_number(properties, props::kWhitecaps, water.whitecaps, 0.0, kMaxWhitecaps);
  water.absorption.x = water_number(properties, props::kAbsorptionRed, water.absorption.x, 0.0, kMaxAbsorption);
  water.absorption.y = water_number(properties, props::kAbsorptionGreen, water.absorption.y, 0.0, kMaxAbsorption);
  water.absorption.z = water_number(properties, props::kAbsorptionBlue, water.absorption.z, 0.0, kMaxAbsorption);
  return water;
}

// The UV set a texture slot reads: glTF's texCoord (its texture transform's, when that says one),
// when it is one the engine keeps (else the first).
int uv_set_of(const cgltf_texture_view& view) {
  const bool own = view.has_transform && view.transform.has_texcoord;
  const int set = own ? view.transform.texcoord : view.texcoord;
  return set == kSecondUvSet ? kSecondUvSet : kFirstUvSet;
}

UvSets uv_sets_of(const cgltf_material& material) {
  UvSets sets;
  sets.base_color = uv_set_of(material.pbr_metallic_roughness.base_color_texture);
  sets.metallic_roughness = uv_set_of(material.pbr_metallic_roughness.metallic_roughness_texture);
  sets.normal = uv_set_of(material.normal_texture);
  sets.occlusion = uv_set_of(material.occlusion_texture);
  sets.emissive = uv_set_of(material.emissive_texture);
  return sets;
}

// Whether a slot moves the coordinates of the UV set `set`.
bool moves_set(const cgltf_texture_view& view, int set) { return view.has_transform && uv_set_of(view) == set; }

// The first texture slot of the material that says how the base color's UV set is moved (the base
// color's own first), or none: a slot on the other set moves nothing the engine moves.
const cgltf_texture_view* transformed_view(const cgltf_material& material, int base_set) {
  const cgltf_texture_view* views[] = {&material.pbr_metallic_roughness.base_color_texture, &material.normal_texture,
                                       &material.pbr_metallic_roughness.metallic_roughness_texture,
                                       &material.occlusion_texture, &material.emissive_texture};
  for (const cgltf_texture_view* view : views) {
    if (moves_set(*view, base_set)) return view;
  }
  return nullptr;
}

// KHR_texture_transform's offset, rotation (radians, counterclockwise as the picture shows it) and
// scale, as one matrix: offset times rotation times scale.
UvTransform uv_transform_of(const cgltf_material& material, int base_set) {
  const cgltf_texture_view* view = transformed_view(material, base_set);
  if (view == nullptr) return {};
  const cgltf_texture_transform& t = view->transform;
  const float cosine = std::cos(t.rotation);
  const float sine = std::sin(t.rotation);
  return {cosine * t.scale[0], sine * t.scale[1], -sine * t.scale[0], cosine * t.scale[1], t.offset[0], t.offset[1]};
}

// How the material is shaded, as its custom properties say: dithered, skin, foliage.
void read_shading(const cgltf_material& material, MaterialDesc& out) {
  out.dithered = dithered(material);
  out.skin = skin(material);
  out.foliage = foliage(material);
  if (material.extras.data != nullptr) read_scatter(parse_extras(material.extras.data).properties, out);
}

// How the material's alpha is used (its mode and cut-off), and whether both its faces show.
void read_alpha(const cgltf_material& material, MaterialDesc& out) {
  out.alpha_mode = alpha_mode_of(material.alpha_mode);
  out.alpha_cutoff = material.alpha_cutoff;
  out.double_sided = material.double_sided;
}

}  // namespace

ImageData GltfReader::load_image(const cgltf_image& image, const std::filesystem::path& file) const {
  ImageData out;
  out.file_extension = image_extension(image);
  if (image.buffer_view != nullptr) {
    out.encoded = embedded_bytes(*image.buffer_view);
  } else if (!file.empty()) {
    // (Only a picture file of the scene's own folder, and not one of any size.)
    out.encoded = read_file_up_to(file, gltf_checks::kMaxImageFileBytes).value_or(std::vector<std::uint8_t>());
    if (file.has_extension()) out.file_extension = file.extension().string();
  }
  return out;
}

void GltfReader::load_images() {
  for (cgltf_size i = 0; i < data_.images_count; ++i) {
    ImageData image = load_image(data_.images[i], image_files_[i]);
    if (image.encoded.empty()) warn("image " + std::to_string(i) + " has no readable data");
    result_.scene.images.push_back(std::move(image));
  }
}

int GltfReader::image_of(const cgltf_texture_view& view) const {
  if (view.texture == nullptr) return kNoIndex;
  const cgltf_texture& texture = *view.texture;
  const int ktx2 = index_of(has_basisu_image(texture) ? texture.basisu_image : nullptr, data_.images);
  if (shows_ktx2(result_.scene.images, ktx2, texture)) return ktx2;
  return index_of(fallback_image(texture), data_.images);
}

void GltfReader::read_pbr(const cgltf_material& material, MaterialDesc& out) const {
  if (!material.has_pbr_metallic_roughness) return;
  const auto& pbr = material.pbr_metallic_roughness;
  const float* color = pbr.base_color_factor;
  out.base_color = {color[kRedChannel], color[kGreenChannel], color[kBlueChannel], color[kAlphaChannel]};
  out.metallic = pbr.metallic_factor;
  out.roughness = pbr.roughness_factor;
  out.base_color_image = image_of(pbr.base_color_texture);
  out.metallic_roughness_image = image_of(pbr.metallic_roughness_texture);
}

void GltfReader::read_clearcoat(const cgltf_material& material, MaterialDesc& out) const {
  if (!material.has_clearcoat) return;
  const auto& coat = material.clearcoat;
  out.clearcoat.factor = coat.clearcoat_factor;
  out.clearcoat.roughness = coat.clearcoat_roughness_factor;
  out.clearcoat.factor_image = image_of(coat.clearcoat_texture);
  out.clearcoat.roughness_image = image_of(coat.clearcoat_roughness_texture);
  out.clearcoat.normal_image = image_of(coat.clearcoat_normal_texture);
  if (out.clearcoat.normal_image != kNoIndex) out.clearcoat.normal_scale = coat.clearcoat_normal_texture.scale;
}

void GltfReader::read_specular(const cgltf_material& material, MaterialDesc& out) const {
  if (material.has_ior) out.specular.ior = material.ior.ior;
  if (!material.has_specular) return;
  const cgltf_specular& specular = material.specular;
  out.specular.factor = specular.specular_factor;
  out.specular.color = vec3_from(specular.specular_color_factor);
  out.specular.factor_image = image_of(specular.specular_texture);
  out.specular.color_image = image_of(specular.specular_color_texture);
}

int GltfReader::named_texture_of(const cgltf_material& material, const char* name) const {
  if (material.extras.data == nullptr) return kNoIndex;
  const std::optional<double> said = get_number(parse_extras(material.extras.data).properties, name);
  if (!said || !names_texture(said, data_.textures_count)) return kNoIndex;
  cgltf_texture_view view{};
  view.texture = &data_.textures[static_cast<cgltf_size>(*said)];
  return image_of(view);
}

void GltfReader::read_detail_textures(const cgltf_material& material, MaterialDesc& out) const {
  out.normal_image = image_of(material.normal_texture);
  if (out.normal_image != kNoIndex) out.normal_scale = material.normal_texture.scale;
  out.occlusion_image = image_of(material.occlusion_texture);
  if (out.occlusion_image != kNoIndex) out.occlusion_strength = material.occlusion_texture.scale;
  out.emissive_image = image_of(material.emissive_texture);
  out.skin_mask_image = named_texture_of(material, props::kSkinMask);
}

void GltfReader::read_translucency(const cgltf_material& material, MaterialDesc& out) const {
  out.translucency = translucency(material);
  out.translucency_image = named_texture_of(material, props::kTranslucencyMap);
  if (!material.has_diffuse_transmission) return;
  const cgltf_diffuse_transmission& transmission = material.diffuse_transmission;
  // The extension's tint of the light through, even where the custom map and share win over its
  // own: no custom property says a tint.
  const Vec3 tint = vec3_from(transmission.diffuse_transmission_color_factor);
  out.translucency_color = {share_of(tint.x), share_of(tint.y), share_of(tint.z)};
  if (out.translucency_image != kNoIndex) return;
  if (!says(material, props::kTranslucency)) out.translucency = share_of(transmission.diffuse_transmission_factor);
  out.translucency_image = image_of(transmission.diffuse_transmission_texture);
  out.translucency_channel = kTranslucencyInAlpha;
}

MaterialDesc GltfReader::load_material(const cgltf_material& material) const {
  MaterialDesc out;
  out.name = text_or(material.name, "");
  read_pbr(material, out);
  read_detail_textures(material, out);
  read_clearcoat(material, out);
  read_specular(material, out);
  out.uv_sets = uv_sets_of(material);
  out.uv_transform = uv_transform_of(material, out.uv_sets.base_color);
  out.water = water_of(material);
  out.emissive = emissive_of(material);
  read_alpha(material, out);
  read_shading(material, out);
  read_translucency(material, out);
  return out;
}

void GltfReader::load_materials() {
  for (cgltf_size i = 0; i < data_.materials_count; ++i) {
    result_.scene.materials.push_back(load_material(data_.materials[i]));
  }
  mark_unshown_fallbacks(data_, result_.scene.images, result_.scene.materials);
}

}  // namespace redgem
