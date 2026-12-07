// Far meadows (see render/ground_cover.hpp): what each scattered set that hands over to its ground
// layer looks like on the whole, measured once on the graphics card, and told to the lit shader
// with its terrain.

#include <algorithm>
#include <cmath>

#include "render/gl_extras.hpp"
#include "render/renderer_impl.hpp"
#include "render/shaders/mesh_mean.hpp"
#include "raymath.h"
#include "rlgl.h"

namespace redgem {

using namespace render_detail;

namespace {

constexpr int kMeanSide = 64;  // pixels a side of the target a mesh's color is summed from
constexpr int kMeanFormat = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32;
constexpr int kOneLevel = 1;
constexpr std::size_t kFloatsPerTexel = 4;
constexpr std::size_t kRed = 0;
constexpr std::size_t kGreen = 1;
constexpr std::size_t kBlue = 2;
constexpr std::size_t kCovered = 3;
constexpr float kNothingSeen = 0.0f;
// A meadow is seen from afar nearly side on: its copies' tops and fronts, not what is under them.
constexpr float kGrazingDegrees = 10.0f;
constexpr float kSmallest = 1e-3f;     // meters: the least a mesh's radius is taken as
constexpr int kSides = 4;              // it is looked at from, around it
constexpr float kAround = kPi / 2.0f;  // between them
constexpr float kBack = 2.0f;          // the camera's distance, in the mesh's radii

bool covers_ground(const ScatterSet& set) { return set.cover_node != kNoIndex && set.cover_layer != kNoIndex; }

// The sums of the target's pixels: linear color where the mesh covers them, and how many it does.
void add_up(const std::vector<float>& texels, std::array<float, kFloatsPerTexel>& sum) {
  for (std::size_t at = 0; at < texels.size(); ++at) sum[at % kFloatsPerTexel] += texels[at];
}

// An orthographic camera on the mesh's bounds, low over the ground, from the `side`th of kSides.
Camera3D grazing_camera(const Bounds& bounds, int side) {
  const Vec3 center = (bounds.min + bounds.max) * kHalf;
  const float radius = std::max(length(bounds.max - bounds.min) * kHalf, kSmallest);
  const float around = static_cast<float>(side) * kAround;
  const float grazing = degrees_to_radians(kGrazingDegrees);
  const Vec3 toward{std::cos(grazing) * std::cos(around), std::sin(grazing), std::cos(grazing) * std::sin(around)};
  Camera3D camera{};
  camera.position = render_math::to_raylib(center + toward * (radius * kBack));
  camera.target = render_math::to_raylib(center);
  camera.up = Vector3{0.0f, 1.0f, 0.0f};
  camera.fovy = radius * kBack;
  camera.projection = CAMERA_ORTHOGRAPHIC;
  return camera;
}

// Below what alpha a material's texel is not drawn: none for an opaque one, its cutoff for a
// cut-out, and half for a blended one (where it hides more than it shows).
float drawn_cutoff(const MaterialDesc& material) {
  if (material.alpha_mode == AlphaMode::Opaque) return 0.0f;
  return material.alpha_mode == AlphaMode::Mask ? material.alpha_cutoff : kDefaultAlphaCutoff;
}

// The shares of the terrain at `node`, added when it has none yet.
std::vector<render_math::CoverShare>& shares_of(int node, std::vector<std::vector<render_math::CoverShare>>& shares,
                                                std::vector<int>& nodes) {
  const auto found = std::find(nodes.begin(), nodes.end(), node);
  if (found != nodes.end()) return shares[static_cast<std::size_t>(found - nodes.begin())];
  nodes.push_back(node);
  return shares.emplace_back();
}

}  // namespace

void Renderer::Impl::load_mean_pass() {
  mean_shader = compile_shader(shaders::mesh_mean_vertex().c_str(), shaders::mesh_mean_fragment().c_str(), "mesh mean");
  mean_blades = find_blade_uniforms(mean_shader);
  mean_target = LoadRenderTexture(kMeanSide, kMeanSide);
  rlUnloadTexture(mean_target.texture.id);
  mean_target.texture.id = rlLoadTexture(nullptr, kMeanSide, kMeanSide, kMeanFormat, kOneLevel);
  mean_target.texture.format = kMeanFormat;
  rlFramebufferAttach(mean_target.id, mean_target.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
}

void Renderer::Impl::release_mean_pass() {
  if (loaded(mean_target)) UnloadRenderTexture(mean_target);
  mean_target = RenderTexture2D{};
  if (loaded(mean_shader)) UnloadShader(mean_shader);
  mean_shader = Shader{};
}

// The mesh drawn into the small target, seen low from one side: what of it shows there.
void Renderer::Impl::draw_mesh_mean(int mesh, int side) {
  BeginTextureMode(mean_target);
  ClearBackground(::Color{0, 0, 0, 0});
  BeginMode3D(grazing_camera(mesh_bounds[static_cast<std::size_t>(mesh)], side));
  rlDisableBackfaceCulling();  // cards and leaves are seen from both sides
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(mesh)]) draw_part_mean(part);
  rlEnableBackfaceCulling();
  EndMode3D();
  EndTextureMode();
}

// One part of a mesh drawn for its mean color: with its blades, for a blade mesh.
void Renderer::Impl::draw_part_mean(const GpuPrimitive& part) {
  if (!is_index_of(part.material, materials.size())) return;
  Material seen = materials[static_cast<std::size_t>(part.material)];
  seen.shader = mean_shader;
  send(mean_shader, shaders::kMeanCutoff, drawn_cutoff(factors_of(part.material)));
  rlEnableShader(mean_shader.id);
  send_blades(part, mean_blades);
  DrawMesh(part.mesh, seen, MatrixIdentity());
}

// The mean linear color a mesh shows seen low from around it, where it is opaque; none when
// nothing of it shows.
std::optional<Vec3> Renderer::Impl::measure_mesh_color(int mesh) {
  if (!loaded(mean_target)) load_mean_pass();
  std::array<float, kFloatsPerTexel> sum{};
  for (int side = 0; side < kSides; ++side) {
    draw_mesh_mean(mesh, side);
    add_up(read_float_pixels(mean_target.id, kMeanSide, kMeanSide), sum);
  }
  if (sum[kCovered] <= kNothingSeen) return std::nullopt;
  return Vec3{sum[kRed], sum[kGreen], sum[kBlue]} * (1.0f / sum[kCovered]);
}

std::optional<Vec3> Renderer::Impl::mean_color(int mesh) {
  const auto found = mesh_colors.find(mesh);
  if (found != mesh_colors.end()) return found->second;
  const std::optional<Vec3> color = measure_mesh_color(mesh);
  mesh_colors.emplace(mesh, color);
  return color;
}

void Renderer::Impl::forget_mesh_colors() {
  mesh_colors.clear();
  covers_stale = true;
}

// Only where terrains' ground layers are drawn: elsewhere there is nothing to measure for.
bool Renderer::Impl::draws_ground_covers() const { return lit_features.terrain && has_terrains(); }

void Renderer::Impl::lay_out_ground_covers() {
  covers_stale = false;
  ground_covers.clear();
  if (!draws_ground_covers()) return;
  std::vector<std::vector<render_math::CoverShare>> shares;
  std::vector<int> nodes;
  for (const render_math::CoverSource& source : cover_sources) {
    const std::optional<render_math::CoverShare> share = measured_share(source);
    if (share) shares_of(source.node, shares, nodes).push_back(*share);
  }
  for (std::size_t at = 0; at < nodes.size(); ++at)
    ground_covers.push_back(render_math::ground_cover(nodes[at], shares[at]));
}

// A source's share with its mesh's color; none when nothing of the mesh is seen.
std::optional<render_math::CoverShare> Renderer::Impl::measured_share(const render_math::CoverSource& source) {
  const std::optional<Vec3> color = mean_color(source.mesh);
  if (!color) return std::nullopt;
  render_math::CoverShare share = source.share;
  share.color = hadamard(*color, share.color);
  return share;
}

// What a set brings to its layer, when it hands over to one: the copies seen last (its farthest
// level's mesh).
void Renderer::Impl::add_cover_source(const ScatterSet& set) {
  if (!covers_ground(set)) return;
  const std::vector<ScatterLevel> levels = scatter_levels(set);
  if (levels.empty() || !is_index_of(levels.back().mesh, meshes.size())) return;
  const int mesh = levels.back().mesh;
  cover_sources.push_back(render_math::cover_source(set, mesh, mesh_bounds[static_cast<std::size_t>(mesh)]));
}

// The cover of the terrain at `node`, or none.
void Renderer::Impl::send_ground_cover(int node) const {
  static const render_math::GroundCover kNoCover{};
  const render_math::GroundCover* cover = &kNoCover;
  for (const render_math::GroundCover& laid : ground_covers) {
    if (laid.node == node) cover = &laid;
  }
  rlSetUniform(terrain_uniforms.cover, cover->colors.data(), SHADER_UNIFORM_VEC4, kMaxTerrainLayers);
  rlSetUniform(terrain_uniforms.cover_range, cover->ranges.data(), SHADER_UNIFORM_VEC2, kMaxTerrainLayers);
}

}  // namespace redgem
