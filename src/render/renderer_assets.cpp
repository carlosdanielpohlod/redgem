// A scene's assets on the graphics card: its textures, materials and meshes.

#include "render/renderer_impl.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "render/crown_shade.hpp"
#include "render/frame_hitches.hpp"
#include "render/leaf_through.hpp"
#include "render/material_alpha.hpp"
#include "render/mesh_builder.hpp"
#include "render/mesh_pieces.hpp"
#include "render/morph_shapes.hpp"
#include "render/render_config.hpp"
#include "render/texture_loading.hpp"
#include "render/texture_readback.hpp"
#include "scene/scene_config.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::to_raylib;

constexpr int kShortNumbers = 0x1403;  // GL_UNSIGNED_SHORT, which rlgl has no name for
// Where raylib binds every shader's vertexBoneIds (RL_DEFAULT_SHADER_ATTRIB_LOCATION_BONEIDS in
// its config.h, which its headers do not show).
constexpr int kJointsLocation = 7;

// The image index of a material's color picture, or kNoIndex.
int base_image_of(const SceneDesc& desc, int material) {
  if (!is_index_of(material, desc.materials.size())) return kNoIndex;
  const int image = desc.materials[static_cast<std::size_t>(material)].base_color_image;
  return is_index_of(image, desc.images.size()) ? image : kNoIndex;
}

// A scene's picture on the CPU: decoded from its file's bytes, or read back from its texture once
// they were let go (see release_picture_files).
Image cpu_picture(const SceneDesc& desc, const std::vector<Texture2D>& textures, int image) {
  const ImageData& data = desc.images[static_cast<std::size_t>(image)];
  if (!data.released) return decode_picture(data.encoded);
  return is_index_of(image, textures.size()) ? picture_from_card(textures[static_cast<std::size_t>(image)]) : Image{};
}

// A material's color picture as RGBA bytes; an invalid image when it has none or it cannot be read.
Image base_picture(const SceneDesc& desc, const std::vector<Texture2D>& textures, int material) {
  const int image = base_image_of(desc, material);
  if (image == kNoIndex) return Image{};
  Image picture = cpu_picture(desc, textures, image);
  if (IsImageValid(picture)) ImageFormat(&picture, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  return picture;
}

// A picture as rendering helpers read it: RGBA bytes, rows top first (none when invalid).
render_math::RgbaPicture rgba_of(const Image& picture) {
  if (!IsImageValid(picture)) return {};
  return {static_cast<const std::uint8_t*>(picture.data), picture.width, picture.height};
}

// Whether a material's leaves let light through by the same textures, read the same way.
bool same_leaf_textures(const render_detail::LeafThrough& was, const render_detail::LeafThrough& now) {
  return was.map == now.map && was.color == now.color && was.channel == now.channel;
}

// A skinned piece's joints, where the lit shader takes them (vertexBoneIds), 16 bits each. The
// mesh keeps the buffer: releasing the mesh releases it.
void upload_joints(Mesh& mesh, const std::vector<std::uint16_t>& joints) {
  rlEnableVertexArray(mesh.vaoId);
  const int bytes = static_cast<int>(joints.size() * sizeof(std::uint16_t));
  mesh.vboId[kJointsLocation] = rlLoadVertexBuffer(joints.data(), bytes, false);
  rlSetVertexAttribute(kJointsLocation, config::kJointsPerVertex, kShortNumbers, false, 0, 0);
  rlEnableVertexAttribute(kJointsLocation);
  rlDisableVertexArray();
}

bool same_color(const redgem::Color& a, const redgem::Color& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

// Whether a material shows the same color as before: its base color, picture and cutoff.
bool same_look(const MaterialDesc& was, const MaterialDesc& now) {
  return same_color(was.base_color, now.base_color) && was.base_color_image == now.base_color_image &&
         was.alpha_mode == now.alpha_mode && was.alpha_cutoff == now.alpha_cutoff;
}

// Whether a material's part in a mesh's boxes changed: may it be leaves (its crown), is it water
// (its spray).
bool same_boxes(const MaterialDesc& was, const MaterialDesc& now) {
  return render_math::could_be_foliage(was) == render_math::could_be_foliage(now) &&
         was.water.enabled == now.water.enabled;
}

bool boxes_changed(const std::vector<MaterialDesc>& was, const std::vector<MaterialDesc>& now) {
  if (was.size() != now.size()) return true;
  for (std::size_t i = 0; i < now.size(); ++i) {
    if (!same_boxes(was[i], now[i])) return true;
  }
  return false;
}

// Whether any material's color changed, or materials came or went.
bool looks_changed(const std::vector<MaterialDesc>& was, const std::vector<MaterialDesc>& now) {
  if (was.size() != now.size()) return true;
  for (std::size_t i = 0; i < now.size(); ++i) {
    if (!same_look(was[i], now[i])) return true;
  }
  return false;
}

// Whether a piece has shape keys the morph texels had no room for.
bool lost_shape_keys(const PrimitiveDesc& piece, const GpuPrimitive& part) {
  return !piece.targets.empty() && part.morph_first < 0.0f;
}

// One piece of a mesh, on the graphics card, its shape keys' deltas added to `morph_deltas`. A
// piece that cannot be drawn is reported and left out.
std::optional<GpuPrimitive> upload_piece(const PrimitiveDesc& piece, std::size_t number, const std::string& mesh_name,
                                         std::vector<float>& morph_deltas) {
  std::string error;
  std::optional<Mesh> mesh = build_mesh(piece, error);
  if (!mesh) {
    log::warning("mesh '" + mesh_name + "': " + error);
    return std::nullopt;
  }
  UploadMesh(&*mesh, false);
  count_frame_event(FrameEvent::MeshUpload);
  const std::vector<std::uint16_t> joints = skin_joints(piece);
  if (!joints.empty()) upload_joints(*mesh, joints);
  GpuPrimitive part{*mesh, piece.material, number, !joints.empty()};
  part.morph_first = render_math::append_morph_deltas(morph_deltas, piece, render_math::kMaxTexels);
  if (lost_shape_keys(piece, part)) log::warning("mesh '" + mesh_name + "': too many shape keys to draw, left out");
  return part;
}

// A piece is judged on its own by a view when its primitive was ordered by place and cut into
// several, and it keeps its shape (no bones or shape keys move its vertices out of its sphere).
void judge_alone(GpuPrimitive& part, const PrimitiveDesc& source, const PrimitiveDesc& piece, std::size_t pieces) {
  const bool rigid = !part.skinned && part.morph_first == render_math::kNoMorphs;
  part.judged_alone = pieces > 1 && rigid && source.ordered_by_place;
  part.sphere = render_math::piece_sphere(piece);
}

// Keep the source primitive identity when a large primitive becomes several GPU pieces.
void append_gpu_primitive(std::vector<GpuPrimitive>& parts, const PrimitiveDesc& source, std::size_t original,
                          const std::string& name, std::size_t& number, std::vector<float>& morph_deltas) {
  const std::vector<PrimitiveDesc> pieces =
      split_primitive(source, piece_vertices(source, config::kMaxVerticesPerMesh));
  for (const auto& piece : pieces) {
    auto uploaded = upload_piece(piece, number++, name, morph_deltas);
    if (!uploaded) continue;
    uploaded->primitive = original;
    judge_alone(*uploaded, source, piece, pieces.size());
    parts.push_back(*uploaded);
  }
}

// The parts of a mesh, on the graphics card.
std::vector<GpuPrimitive> upload_mesh(const MeshDesc& mesh_desc, std::vector<float>& morph_deltas) {
  std::vector<GpuPrimitive> primitives;
  std::size_t number = 0;
  for (std::size_t index = 0; index < mesh_desc.primitives.size(); ++index) {
    append_gpu_primitive(primitives, mesh_desc.primitives[index], index, mesh_desc.name, number, morph_deltas);
  }
  return primitives;
}

// Whether `image` is one of the scene's and was decoded. (A material may come from anywhere: it
// gets a texture only for an image the scene really has.)
bool has_texture(const std::vector<Texture2D>& textures, int image) {
  return is_index_of(image, textures.size()) && loaded(textures[static_cast<std::size_t>(image)]);
}

// Whether a map shows white when it has no picture: the color (so it shows as it is) and the mask
// (one the material names but the scene could not decode leaves all of it skin, or lets light
// through all of its leaves, as none does).
bool white_when_blank(int slot) { return slot == MATERIAL_MAP_ALBEDO || slot == render_detail::kMaskMap; }

// What a map of a material without a picture there shows: raylib's white texel for those that are
// white then, nothing for the others (the shader is told they have none).
Texture2D blank_map(int slot) {
  if (!white_when_blank(slot)) return Texture2D{};
  return Texture2D{rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
}

// One map of a material: the texture of its image, or what a material without one shows.
void bind_map(const std::vector<Texture2D>& textures, Material& material, int slot, int image) {
  material.maps[slot].texture =
      has_texture(textures, image) ? textures[static_cast<std::size_t>(image)] : blank_map(slot);
}

// A texture's smaller copies add about a third to what its picture sends.
constexpr std::size_t kMipChainNumerator = 4;
constexpr std::size_t kMipChainDenominator = 3;

template <typename Element>
std::size_t bytes_of(const std::vector<Element>& elements) {
  return elements.size() * sizeof(Element);
}

// Roughly what a mesh sends to the graphics card: its vertices and indices.
std::size_t mesh_bytes(const MeshDesc& mesh) {
  std::size_t bytes = 0;
  for (const PrimitiveDesc& piece : mesh.primitives) {
    bytes += bytes_of(piece.positions) + bytes_of(piece.normals) + bytes_of(piece.texcoords) +
             bytes_of(piece.texcoords1) + bytes_of(piece.colors) + bytes_of(piece.tangents) + bytes_of(piece.indices) +
             bytes_of(piece.joints) + bytes_of(piece.weights);
  }
  return bytes;
}

// What a decoded picture sends: its pixels, and the smaller copies it holds or the card makes.
std::size_t decoded_bytes(const DecodedPicture& picture) {
  if (picture.levels > 1) return picture.pixels.size();
  return picture.pixels.size() * kMipChainNumerator / kMipChainDenominator;
}

bool has_decoded(const SceneDesc& desc, std::size_t image) {
  return image < desc.decoded_images.size() && !desc.decoded_images[image].empty();
}

// Whether a picture is a fallback nothing shows because its texture shows its KTX2 one instead:
// it is not sent to the card at all. (One a material has come to show, in the editor, is sent.)
bool unshown_fallback(const SceneDesc& desc, std::size_t image) {
  return desc.images[image].unshown_fallback && !picture_shown(desc.materials, static_cast<int>(image));
}

// Roughly what a picture sends: its pixels and their smaller copies, or its file's bytes when it
// was not decoded yet. One that is not sent sends nothing.
std::size_t picture_bytes(const SceneDesc& desc, std::size_t image) {
  if (unshown_fallback(desc, image)) return 0;
  if (has_decoded(desc, image)) return decoded_bytes(desc.decoded_images[image]);
  return desc.images[image].encoded.size();
}

}  // namespace

Texture2D Renderer::scene_texture(int image) const {
  const auto& textures = impl_->textures;
  if (!has_texture(textures, image)) return {};
  return textures[static_cast<std::size_t>(image)];
}

std::size_t Renderer::scene_texture_count() const {
  // Every picture dealt with so far: on the card, or left off it as an unshown fallback (whose
  // file's bytes may go with the others').
  return impl_->textures.size();
}

std::uint64_t Renderer::scene_upload_count() const { return impl_->scene_uploads; }

void Renderer::begin_scene_texture_use() { impl_->scene_textures_in_use = true; }

void Renderer::end_scene_texture_use() {
  impl_->scene_textures_in_use = false;
  for (const Texture2D& texture : impl_->retired_scene_textures) UnloadTexture(texture);
  impl_->retired_scene_textures.clear();
}

void Renderer::Impl::upload_new_textures(const SceneDesc& desc) {
  // A fallback left off the card while nothing showed it goes up once a material shows it.
  for (std::size_t i = 0; i < textures.size() && i < desc.images.size(); ++i) {
    if (!loaded(textures[i]) && desc.images[i].unshown_fallback && picture_shown(desc.materials, static_cast<int>(i)))
      textures[i] = scene_picture(desc, i);
  }
  for (std::size_t i = textures.size(); i < desc.images.size(); ++i) textures.push_back(scene_picture(desc, i));
}

Texture2D Renderer::Impl::scene_picture(const SceneDesc& desc, std::size_t image) {
  if (unshown_fallback(desc, image)) return Texture2D{};
  static const DecodedPicture kNotDecoded;
  const bool decoded = image < desc.decoded_images.size();
  const PictureUse use = picture_use(desc.materials, static_cast<int>(image));
  return load_scene_texture(desc.images[image], decoded ? desc.decoded_images[image] : kNotDecoded, use);
}

bool Renderer::Impl::staged_all(const SceneDesc& desc) const {
  return staged.textures.size() >= desc.images.size() && staged.meshes.size() >= desc.meshes.size();
}

std::size_t Renderer::Impl::stage_next(const SceneDesc& desc) {
  const std::size_t image = staged.textures.size();
  if (image < desc.images.size()) {
    staged.textures.push_back(scene_picture(desc, image));
    return picture_bytes(desc, image);
  }
  const MeshDesc& mesh = desc.meshes[staged.meshes.size()];
  staged.meshes.push_back(upload_mesh(mesh, staged.morph_deltas));
  return mesh_bytes(mesh);
}

bool Renderer::Impl::staged_fits(const SceneDesc& desc) const {
  return staged.textures.size() <= desc.images.size() && staged.meshes.size() <= desc.meshes.size();
}

void Renderer::Impl::adopt_staged(const SceneDesc& desc) {
  if (!staged_fits(desc)) return release_staged();
  textures = std::move(staged.textures);
  meshes = std::move(staged.meshes);
  morph_deltas = std::move(staged.morph_deltas);
  for (std::size_t m = 0; m < meshes.size(); ++m) note_mesh_bounds(desc, m);
  note_blade_meshes(desc, 0);
  staged = {};
}

void Renderer::Impl::release_staged() {
  for (const Texture2D& texture : staged.textures) UnloadTexture(texture);
  for (auto& primitives : staged.meshes) {
    for (GpuPrimitive& primitive : primitives) UnloadMesh(primitive.mesh);
  }
  staged = {};
}

Material Renderer::Impl::make_material(redgem::Color base_color) const {
  Material material = LoadMaterialDefault();
  material.shader = shader;
  material.maps[MATERIAL_MAP_ALBEDO].color = to_raylib(base_color);
  return material;
}

// A material with its textures; declared images that could not be decoded use a checkerboard.
Material Renderer::Impl::load_material(const MaterialDesc& source) const {
  Material material = make_material(source.base_color);
  bind_textures(material, source);
  return material;
}

// Each map shows the texture of its image, or what a material without one shows. (Done again as
// the editor gives a slot another picture, or takes it away.)
void Renderer::Impl::bind_textures(Material& material, const MaterialDesc& source) const {
  const std::pair<int, int> maps[] = {{MATERIAL_MAP_ALBEDO, source.base_color_image},
                                      {MATERIAL_MAP_EMISSION, source.emissive_image},
                                      {MATERIAL_MAP_NORMAL, source.normal_image},
                                      {MATERIAL_MAP_ROUGHNESS, source.metallic_roughness_image},
                                      {MATERIAL_MAP_OCCLUSION, source.occlusion_image},
                                      {render_detail::kCoatFactorMap, source.clearcoat.factor_image},
                                      {render_detail::kCoatRoughnessMap, source.clearcoat.roughness_image},
                                      {render_detail::kCoatNormalMap, source.clearcoat.normal_image},
                                      {render_detail::kSpecularMap, source.specular.factor_image},
                                      {render_detail::kSpecularColorMap, source.specular.color_image},
                                      {render_detail::kMaskMap, render_math::mask_image_of(source)}};
  for (const auto& [slot, image] : maps) bind_map(textures, material, slot, image);
}

void Renderer::Impl::upload_new_materials(const SceneDesc& desc) {
  for (std::size_t i = materials.size(); i < desc.materials.size(); ++i) {
    materials.push_back(load_material(desc.materials[i]));
  }
}

void Renderer::Impl::note_leaf_through(const SceneDesc& desc) {
  leaf_through.resize(desc.materials.size());
  for (std::size_t i = 0; i < desc.materials.size(); ++i) {
    render_detail::LeafThrough now = leaf_key(desc.materials[i]);
    if (same_leaf_textures(leaf_through[i], now)) continue;
    now.mean = now.map != 0 ? leaf_through_of(desc, i) : render_math::kAllLeafThrough;
    leaf_through[i] = now;
  }
}

render_detail::LeafThrough Renderer::Impl::leaf_key(const MaterialDesc& material) const {
  const auto id_of = [this](int image) {
    return has_texture(textures, image) ? textures[static_cast<std::size_t>(image)].id : 0U;
  };
  if (!render_math::could_be_foliage(material) || id_of(material.translucency_image) == 0) return {};
  return {id_of(material.translucency_image), id_of(material.base_color_image), material.translucency_channel,
          render_math::kAllLeafThrough};
}

// (The leaves are where the color picture's alpha reaches the usual cutoff: what the material cuts
// at changes the mean little, and changing it does not read the pictures again.)
float Renderer::Impl::leaf_through_of(const SceneDesc& desc, std::size_t material) const {
  const MaterialDesc& factors = desc.materials[material];
  Image map = cpu_picture(desc, textures, factors.translucency_image);
  if (IsImageValid(map)) ImageFormat(&map, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  Image color = base_picture(desc, textures, static_cast<int>(material));
  const float mean =
      render_math::mean_leaf_through(rgba_of(map), factors.translucency_channel, rgba_of(color), kDefaultAlphaCutoff);
  UnloadImage(map);
  UnloadImage(color);
  return mean;
}

float Renderer::Impl::leaf_through_at(int material) const {
  if (!is_index_of(material, leaf_through.size())) return render_math::kAllLeafThrough;
  return leaf_through[static_cast<std::size_t>(material)].mean;
}

void Renderer::Impl::refresh_material_values(const SceneDesc& desc) {
  for (std::size_t i = 0; i < desc.materials.size(); ++i) {
    materials[i].maps[MATERIAL_MAP_ALBEDO].color = to_raylib(desc.materials[i].base_color);
    bind_textures(materials[i], desc.materials[i]);
  }
  if (looks_changed(loaded_factors, desc.materials)) {
    forget_mesh_colors();
    forget_kept_cascades();  // (they cast their shadows by the old ones)
  }
  if (boxes_changed(loaded_factors, desc.materials)) refresh_all_mesh_boxes(desc);
  note_leaf_through(desc);
  loaded_factors = desc.materials;
  skinned_materials = render_math::skinned_materials(desc);
  refresh_material_factors();
  skins = desc.skins;
}

void Renderer::Impl::note_mesh_bounds(const SceneDesc& desc, std::size_t mesh) {
  mesh_bounds.emplace_back();
  mesh_shape_reach.emplace_back();
  mesh_spray.emplace_back();
  mesh_crowns.emplace_back();
  refresh_mesh_boxes(desc.meshes[mesh], desc.materials, mesh_bounds.size() - 1);  // (the place just made)
}

void Renderer::Impl::refresh_mesh_boxes(const MeshDesc& source, const std::vector<MaterialDesc>& materials,
                                        std::size_t mesh) {
  mesh_bounds[mesh] = render_math::drawn_bounds(source);
  mesh_shape_reach[mesh] = length(render_math::shape_key_reach(source));
  mesh_spray[mesh] = render_math::spray_box(source, materials);
  mesh_crowns[mesh] = render_math::crown_box(source, materials);
}

// (Every uploaded mesh's, as its materials say now.)
void Renderer::Impl::refresh_all_mesh_boxes(const SceneDesc& desc) {
  const std::size_t count = std::min(mesh_bounds.size(), desc.meshes.size());
  for (std::size_t m = 0; m < count; ++m) refresh_mesh_boxes(desc.meshes[m], desc.materials, m);
}

void Renderer::Impl::forget_mesh_boxes() {
  mesh_bounds.clear();
  mesh_shape_reach.clear();
  mesh_spray.clear();
  mesh_crowns.clear();
}

void Renderer::Impl::upload_new_meshes(const SceneDesc& desc) {
  const std::size_t first = meshes.size();
  for (std::size_t m = meshes.size(); m < desc.meshes.size(); ++m) {
    meshes.push_back(upload_mesh(desc.meshes[m], morph_deltas));
    note_mesh_bounds(desc, m);
  }
  note_blade_meshes(desc, first);
  if (morph_deltas.size() != morph_texture_floats) remake_morph_texture();
  if (meshes.size() == first) return;
  skinned_materials = render_math::skinned_materials(desc);  // (a new mesh may have a skeleton)
  refresh_material_factors();                                // (or be a plant's)
}

void Renderer::Impl::note_blade_meshes(const SceneDesc& desc, std::size_t first) {
  for (std::size_t m = first; m < meshes.size() && m < desc.meshes.size(); ++m) {
    if (!desc.meshes[m].blades.any()) continue;
    blade_meshes.push_back(static_cast<int>(m));
    for (GpuPrimitive& part : meshes[m]) {
      blade_looks.push_back({desc.meshes[m].blades, columns_for(desc, desc.meshes[m].blades, part.material)});
      part.blades = static_cast<int>(blade_looks.size() - 1);
    }
  }
}

namespace {

// Whether the mesh `at` is on the card, but its description holds nothing any more.
bool emptied_since(const SceneDesc& desc, const std::vector<std::vector<GpuPrimitive>>& meshes, std::size_t at) {
  return at < desc.meshes.size() && desc.meshes[at].primitives.empty() && !meshes[at].empty();
}

}  // namespace

void Renderer::Impl::release_emptied_blade_meshes(const SceneDesc& desc) {
  const auto released = [this, &desc](int mesh) {
    const auto at = static_cast<std::size_t>(mesh);
    if (!emptied_since(desc, meshes, at)) return false;
    for (GpuPrimitive& part : meshes[at]) UnloadMesh(part.mesh);
    meshes[at].clear();
    mesh_colors.erase(mesh);
    return true;
  };
  blade_meshes.erase(std::remove_if(blade_meshes.begin(), blade_meshes.end(), released), blade_meshes.end());
}

// What a blade mesh's shader takes as its columns: its cells' looks, for cards that have them;
// else where the blades of its material's picture run.
std::vector<float> Renderer::Impl::columns_for(const SceneDesc& desc, const BladeLook& look, int material) {
  return look.cards.cells.empty() ? columns_of(desc, material) : look.cards.cells;
}

// Where the blades of a material's picture run, worked out once (one column, the whole picture,
// for a material without one, or one that cannot be read).
const std::vector<float>& Renderer::Impl::columns_of(const SceneDesc& desc, int material) {
  const auto known = blade_columns.find(material);
  if (known != blade_columns.end()) return known->second;
  Image picture = base_picture(desc, textures, material);
  const auto* pixels = IsImageValid(picture) ? static_cast<const std::uint8_t*>(picture.data) : nullptr;
  const auto columns = render_math::blade_columns(pixels, picture.width, picture.height);
  UnloadImage(picture);
  return blade_columns.emplace(material, render_math::column_floats(columns)).first->second;
}

void Renderer::Impl::remake_morph_texture() {
  if (morph_texture != 0) rlUnloadTexture(morph_texture);
  const std::size_t row_floats = static_cast<std::size_t>(render_math::kTexelsPerRow) * render_math::kFloatsPerTexel;
  const std::size_t rows = (morph_deltas.size() + row_floats - 1) / row_floats;
  std::vector<float> whole_rows = morph_deltas;
  whole_rows.resize(rows * row_floats);  // (a texture is whole rows)
  morph_texture = rlLoadTexture(whole_rows.data(), render_math::kTexelsPerRow, static_cast<int>(rows),
                                render_math::kTexelFormat, render_math::kTexelLevels);
  morph_texture_floats = morph_deltas.size();
}

void Renderer::Impl::release_assets() {
  release_terrains();
  release_meshes();
  skins.clear();
  release_textures();
  release_water_fields();
  // Materials share the shader and textures released above; only free their map arrays.
  for (Material& material : materials) MemFree(material.maps);
  materials.clear();
  material_factors.clear();
  loaded_factors.clear();
  leaf_through.clear();
  skinned_materials.clear();
  planted_meshes.clear();  // (the next scene's meshes are other ones)
}

void Renderer::Impl::release_textures() {
  if (scene_textures_in_use) {
    retired_scene_textures.insert(retired_scene_textures.end(), textures.begin(), textures.end());
  } else {
    for (const Texture2D& texture : textures) UnloadTexture(texture);
  }
  textures.clear();
}

void Renderer::Impl::release_morphs() {
  if (morph_texture != 0) rlUnloadTexture(morph_texture);
  morph_texture = 0;
  morph_deltas.clear();
  morph_texture_floats = 0;
}

void Renderer::Impl::release_meshes() {
  release_impostors();              // (pictures of the meshes going)
  scatter_version = kNeverLaidOut;  // the copies laid out name the meshes going, and plant their materials
  for (auto& primitives : meshes) {
    for (GpuPrimitive& primitive : primitives) UnloadMesh(primitive.mesh);
  }
  meshes.clear();
  forget_mesh_boxes();
  blade_looks.clear();
  blade_meshes.clear();
  blade_columns.clear();
  release_morphs();
  see_through_meshes.clear();
  any_see_through = false;
  forget_mesh_colors();
}

}  // namespace redgem
