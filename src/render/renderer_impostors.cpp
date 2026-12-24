// Impostors (render/impostor_atlas.hpp): a mesh's pictures baked the first time a set of scattered
// copies or an object asks to be drawn as one far away, then drawn as a level of detail of its own:
// a quad a copy, its pictures sent for each call that draws it.

#include "render/renderer_impl.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "core/log.hpp"
#include "render/compressed_textures.hpp"
#include "render/mesh_builder.hpp"
#include "render/srgb_mipmaps.hpp"
#include "render/terrain_textures.hpp"

namespace redgem {
namespace {

using namespace render_detail;

// Whether a skeleton deforms any part of a mesh: its pictures could only show it at rest.
bool skinned_parts(const std::vector<GpuPrimitive>& parts) {
  return std::any_of(parts.begin(), parts.end(), [](const GpuPrimitive& part) { return part.skinned; });
}
using render_math::kOff;

// The pictures' alpha is filtered: what stays at least this opaque is drawn (a mesh drawn blended
// is cut there too as its pictures are taken).
constexpr float kPicturesCutoff = 0.5f;
constexpr double kMillisecondsPerSecond = 1000.0;
constexpr std::array<float, render_math::kImpostorChannels> kNoImpostor{kOff, kOff, kOff, kOff};

// How much of a part's base color is left out as the bake takes it: nothing of an opaque one.
float bake_cutoff(const MaterialDesc& factors) {
  if (factors.alpha_mode == AlphaMode::Opaque) return 0.0f;
  return factors.alpha_mode == AlphaMode::Mask ? factors.alpha_cutoff : kPicturesCutoff;
}

// How an impostor answers light: as the mesh's first part does, its pictures cut out, on both sides
// (its quad turns to every eye), without the maps its pictures replace: its leaves let through all
// over what the part's translucency map lets through on average (`leaf_through`).
MaterialDesc impostor_factors(const MaterialDesc& source, float leaf_through) {
  MaterialDesc factors;
  factors.name = source.name;
  factors.metallic = source.metallic;
  factors.roughness = source.roughness;
  factors.foliage = source.foliage;
  factors.translucency = source.translucency * leaf_through;
  factors.translucency_color = source.translucency_color;
  factors.specular.factor = source.specular.factor;
  factors.alpha_mode = AlphaMode::Mask;
  factors.alpha_cutoff = kPicturesCutoff;
  factors.double_sided = true;
  return factors;
}

// An impostor's factors drawn dithered: each pixel shown by the pixel's noise against how much of
// it the pictures cover (shaders/impostor.hpp), which the temporal smoothing averages into a soft
// crown that hides as much of what is behind as the mesh. (Drawn with the opaque surfaces all the
// same; its shadow map dithers it in its own shader.)
MaterialDesc dithered(MaterialDesc factors) {
  factors.alpha_mode = AlphaMode::Blend;
  factors.dithered = true;
  return factors;
}

// The quad an impostor is drawn with, on the card.
std::vector<GpuPrimitive> quad_parts(std::size_t number) {
  std::string error;
  std::optional<Mesh> quad = build_mesh(render_math::impostor_quad(), error);
  if (!quad) return {};
  UploadMesh(&*quad, false);
  GpuPrimitive part{*quad};
  part.impostor = static_cast<int>(number);
  return {part};
}

// A picture made a texture read with its smaller copies, never past its edge.
Texture2D smooth(Texture2D texture) {
  SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
  SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
  return texture;
}

Image image_of(std::vector<std::uint8_t>& bytes, int side) {
  return Image{bytes.data(), side, side, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
}

// Bytes uploaded as they are, the card making their smaller copies.
Texture2D upload_bytes(std::vector<std::uint8_t>& bytes, int side) {
  Texture2D texture = LoadTextureFromImage(image_of(bytes, side));
  GenTextureMipmaps(&texture);
  return smooth(texture);
}

// The pictures' colors with their smaller copies, made in linear light, each texel's alpha the
// share of it that was drawn; compressed where the card takes it (a quarter of the memory).
Texture2D upload_colors(const std::vector<std::uint8_t>& bytes, int side) {
  MipChain chain = srgb_mip_chain(bytes.data(), side, side, kRgbaChannels);
  const Image image{chain.bytes.data(), side, side, chain.levels, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  const Texture2D compressed = upload_driver_compressed(image);
  return smooth(compressed.id != 0 ? compressed : LoadTextureFromImage(image));
}

// Whether the card can take the pictures into an atlas `side` pixels across.
bool card_holds(int side) { return impostor_atlas_allowed(side) && side <= largest_target_side(); }

}  // namespace

ImpostorDesc Renderer::Impl::sharp_impostor(ImpostorDesc asked, int impostor, float scale,
                                            const render_math::LevelEnd& end) const {
  if (!render_math::is_impostor_mesh(impostor)) return asked;
  const GpuImpostor& made = impostors[render_math::impostor_number(impostor)];
  const auto height = static_cast<float>(render_math::sharp_view_height(hdr.texture.height));
  const float sharp =
      render_math::sharp_impostor_from(made.atlas, made.sphere.radius * scale, height, end.tan_half_fov);
  if (sharp + end.fade < end.to) asked.from = std::max(asked.from, sharp);
  return asked;
}

bool Renderer::Impl::impostor_possible(int mesh, const ImpostorDesc& asked) const {
  if (!is_index_of(mesh, meshes.size()) || blade_mesh(mesh)) return false;
  if (skinned_parts(meshes[static_cast<std::size_t>(mesh)])) return false;
  return has_texture_units(kImpostorSurfaceSlot + 1) && card_holds(asked.atlas);
}

int Renderer::Impl::impostor_of(int mesh, const ImpostorDesc& asked) {
  if (!impostor_possible(mesh, asked)) return kNoIndex;
  const render_math::ImpostorAtlas atlas{fitted_impostor_views(asked.views, asked.atlas), asked.atlas};
  const auto made = std::find_if(impostors.begin(), impostors.end(), [mesh, atlas](const GpuImpostor& impostor) {
    return impostor.mesh == mesh && impostor.atlas.side == atlas.side && impostor.atlas.frames == atlas.frames;
  });
  if (made != impostors.end()) return render_math::impostor_mesh(static_cast<std::size_t>(made - impostors.begin()));
  impostors.push_back(bake(mesh, atlas));
  return render_math::impostor_mesh(impostors.size() - 1);
}

GpuImpostor Renderer::Impl::bake(int mesh, const render_math::ImpostorAtlas& atlas) {
  if (!loaded(bake_program.shader)) bake_program = load_bake_program();
  const double started = GetTime();
  GpuImpostor impostor{mesh, quad_parts(impostors.size()), {}, {}, make_material(redgem::Color{}), {}, sphere_of(mesh),
                       atlas};
  impostor.factors = impostor_factors(factors_of(lit_like(mesh)), leaf_through_at(lit_like(mesh)));
  upload_pictures(impostor, bake_impostor(bake_program, bake_parts(mesh), impostor.sphere, atlas));
  const double milliseconds = (GetTime() - started) * kMillisecondsPerSecond;
  log::info("impostor of mesh " + std::to_string(mesh) + " baked in " + std::to_string(milliseconds) + " ms");
  return impostor;
}

int Renderer::Impl::lit_like(int mesh) const {
  const std::vector<GpuPrimitive>& parts = meshes[static_cast<std::size_t>(mesh)];
  const auto leaves = std::find_if(parts.begin(), parts.end(), [this](const GpuPrimitive& part) {
    return factors_of(part.material).foliage || factors_of(part.material).alpha_mode != AlphaMode::Opaque;
  });
  if (leaves != parts.end()) return leaves->material;
  return parts.empty() ? kNoIndex : parts.front().material;
}

void Renderer::Impl::refresh_impostor_factors() {
  for (GpuImpostor& impostor : impostors) {
    const int material = lit_like(impostor.mesh);
    impostor.factors = impostor_factors(factors_of(material), leaf_through_at(material));
  }
}

std::vector<BakePart> Renderer::Impl::bake_parts(int mesh) const {
  std::vector<BakePart> parts;
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(mesh)]) {
    const MaterialDesc& factors = factors_of(part.material);
    const Material& material = is_index_of(part.material, materials.size())
                                   ? materials[static_cast<std::size_t>(part.material)]
                                   : fallback_material;
    const auto color = render_math::color_floats(material.maps[MATERIAL_MAP_ALBEDO].color);
    parts.push_back({&part.mesh, material.maps[MATERIAL_MAP_ALBEDO].texture.id, color, bake_cutoff(factors),
                     static_cast<float>(factors.uv_sets.base_color)});
  }
  return parts;
}

render_math::ImpostorSphere Renderer::Impl::sphere_of(int mesh) const {
  std::vector<const float*> positions;
  std::vector<std::size_t> vertices;
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(mesh)]) {
    if (part.mesh.vertices == nullptr) continue;
    positions.push_back(part.mesh.vertices);
    vertices.push_back(static_cast<std::size_t>(part.mesh.vertexCount));
  }
  return render_math::impostor_sphere(mesh_bounds[static_cast<std::size_t>(mesh)], positions, vertices);
}

void Renderer::Impl::upload_pictures(GpuImpostor& impostor, render_math::ImpostorPixels pixels) const {
  render_math::fill_background(pixels, impostor.atlas);
  impostor.color = upload_colors(pixels.color, impostor.atlas.side);
  impostor.surface = upload_bytes(pixels.surface, impostor.atlas.side);
  limit_texture_levels(impostor.color.id, render_math::deepest_atlas_level(impostor.atlas));
  limit_texture_levels(impostor.surface.id, render_math::deepest_atlas_level(impostor.atlas));
  impostor.material.maps[MATERIAL_MAP_ALBEDO].texture = impostor.color;
}

void Renderer::Impl::rebake_impostors(int mesh) {
  for (GpuImpostor& impostor : impostors) {
    if (impostor.mesh != mesh) continue;
    UnloadTexture(impostor.color);
    UnloadTexture(impostor.surface);
    impostor.sphere = sphere_of(mesh);
    upload_pictures(impostor, bake_impostor(bake_program, bake_parts(mesh), impostor.sphere, impostor.atlas));
  }
}

void Renderer::Impl::release_impostors() {
  // The copies laid out name the impostors going: they are laid out again before they are drawn.
  if (!impostors.empty()) scatter_version = kNeverLaidOut;
  for (GpuImpostor& impostor : impostors) {
    for (GpuPrimitive& part : impostor.parts) UnloadMesh(part.mesh);
    UnloadTexture(impostor.color);
    UnloadTexture(impostor.surface);
    MemFree(impostor.material.maps);
  }
  impostors.clear();
}

const std::vector<GpuPrimitive>& Renderer::Impl::parts_of(int mesh) const {
  if (render_math::is_impostor_mesh(mesh)) return impostors[render_math::impostor_number(mesh)].parts;
  return meshes[static_cast<std::size_t>(mesh)];
}

bool Renderer::Impl::drawable(int mesh) const {
  if (render_math::is_impostor_mesh(mesh)) return render_math::impostor_number(mesh) < impostors.size();
  return is_index_of(mesh, meshes.size());
}

const MaterialDesc& Renderer::Impl::part_factors(const GpuPrimitive& part) const {
  if (part.impostor != kNoIndex) return impostors[static_cast<std::size_t>(part.impostor)].factors;
  return factors_of(part.material);
}

bool Renderer::Impl::dithers_impostors(render_math::AlphaPass pass) const {
  return temporal.on && pass != render_math::AlphaPass::Shadow;
}

void Renderer::Impl::draw_impostor_part(const GpuPrimitive& part, const InstanceRun& run, ObjectPass& pass) {
  const GpuImpostor& impostor = impostors[static_cast<std::size_t>(part.impostor)];
  apply_factors(dithers_impostors(pass.alpha) ? dithered(impostor.factors) : impostor.factors, pass.alpha);
  bind_material(pass.meshes, impostor.material);
  pass.last_material = kNoMaterialYet;  // (the next part's is sent again)
  use_terrain(kNoIndex, pass);
  send_part(part, pass);
  send_impostor(impostor, pass.morph.impostor);
  rlDisableBackfaceCulling();
  draw_instances(pass.meshes, part.mesh, run);
  rlEnableBackfaceCulling();
  rlSetUniform(pass.morph.impostor.shape, kNoImpostor.data(), SHADER_UNIFORM_VEC4, 1);  // (the next part is none)
}

void Renderer::Impl::send_impostor(const GpuImpostor& impostor, const ImpostorUniforms& uniforms) const {
  const std::array<float, render_math::kImpostorChannels> shape{
      static_cast<float>(impostor.atlas.frames), impostor.sphere.radius, render_math::cell_inset(impostor.atlas),
      render_math::cell_share(impostor.atlas)};
  rlSetUniform(uniforms.shape, shape.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(uniforms.center, &impostor.sphere.center.x, SHADER_UNIFORM_VEC3, 1);
  rlActiveTextureSlot(kImpostorSurfaceSlot);
  rlEnableTexture(impostor.surface.id);
}

}  // namespace redgem
