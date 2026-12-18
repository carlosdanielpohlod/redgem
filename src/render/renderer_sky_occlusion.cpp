// How much of the sky each surface sees (sky_occlusion.hpp): the scene's depth seen from directions
// spread over the sky, one view drawn now and then into its tile of one atlas, which the camera's
// ambient occlusion pass looks up (shaders/lit_sky_occlusion.hpp).

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <array>
#include <cmath>

#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

static_assert(render_math::kSkySettleFrames == render_math::kSettleFrames + 1, "views wait for still casters");

using namespace render_detail;
using render_math::kSkyViews;
using render_math::to_raylib;

constexpr float kSkyTexel = render_math::kSkyViewExtent / static_cast<float>(render_math::kSkyTileTexels);
constexpr auto kSkyRows = static_cast<std::size_t>(render_math::kSkyRows);
constexpr float kSkyViewNear = 1.0f;  // meters from each view's eye its depth starts
// A surface is looked up this many texels off itself along its normal, and only what is nearer the
// view than it by this many texels more covers it: its own face, slanted across a texel, does not.
constexpr float kSkyNormalOffset = 1.5f;
constexpr float kSkyDepthBias = 1.0f;
// Only what looks this big (radians: radius over distance) covers the sky: grass and pebbles are
// the camera's ambient occlusion's; a scattered copy must look bigger still.
constexpr float kSkySmallestAngle = 0.03f;
constexpr float kSkySmallestCopyAngle = 0.05f;
// Levels of detail are picked as if each object were this many times farther than the shadows
// judge it: a texel here is 30 cm across, and the lighter levels cover the sky as much.
constexpr float kSkyLevelBias = 4.0f;

int atlas_pixels(float uv) {
  return static_cast<int>(std::lround(uv * static_cast<float>(render_math::kSkyAtlasSize)));
}

// Drawing into one tile of the atlas, cleared to the far depth (white), and back out of it.
void begin_sky_tile(const RenderTexture2D& atlas, render_math::SkyTile tile) {
  rlSetClipPlanes(kSkyViewNear, render_math::kSkyViewDepth);
  BeginTextureMode(atlas);
  rlViewport(atlas_pixels(tile.x), atlas_pixels(tile.y), render_math::kSkyTileTexels, render_math::kSkyTileTexels);
  rlEnableScissorTest();
  rlScissor(atlas_pixels(tile.x), atlas_pixels(tile.y), render_math::kSkyTileTexels, render_math::kSkyTileTexels);
  ClearBackground(kWhite);
}

void end_sky_tile(double game_near, double game_far) {
  rlDisableScissorTest();
  EndTextureMode();
  rlSetClipPlanes(game_near, game_far);
}

// View `view` of the sky: looking down its direction at `eye`, moved across in whole texels.
Camera3D sky_camera(int view, Vec3 eye) {
  const render_math::SunView place = render_math::snapped_sun_view(
      to_raylib(eye), render_math::sky_view_direction(view), kSkyTexel, render_math::kSkyViewDistance);
  Camera3D camera{};
  camera.projection = CAMERA_ORTHOGRAPHIC;
  camera.fovy = render_math::kSkyViewExtent;
  camera.position = place.position;
  camera.target = place.target;
  camera.up = place.up;
  return camera;
}

// Each view's matrix as the lit shader's rows: x, y and depth (an orthographic view's last row is
// 0 0 0 1).
std::array<Vector4, kSkyViews * kSkyRows> view_rows(const std::array<Matrix, kSkyViews>& matrices) {
  std::array<Vector4, kSkyViews * kSkyRows> rows{};
  for (std::size_t i = 0; i < matrices.size(); ++i) {
    const Matrix& m = matrices[i];
    Vector4* at = &rows[i * kSkyRows];
    at[kXOffset] = {m.m0, m.m4, m.m8, m.m12};
    at[kYOffset] = {m.m1, m.m5, m.m9, m.m13};
    at[kZOffset] = {m.m2, m.m6, m.m10, m.m14};
  }
  return rows;
}

}  // namespace

// Only where the lit pass reads the ambient occlusion's picture, which holds what the views say.
bool Renderer::Impl::sky_occlusion_wanted(const Environment& env) {
  return env.ambient_occlusion > 0.0f && has_texture_units(kScreenShadeSlot + 1) && ensure_sky_atlas();
}

bool Renderer::Impl::sky_views_ready() const { return loaded(sky_atlas) && sky_views.drawn.back(); }

void Renderer::Impl::draw_sky_occlusion(const Environment& env, Vec3 eye) {
  const bool wanted = sky_occlusion_wanted(env);
  send(shader, lit_uniforms.sky_occlusion_on, wanted && sky_views_ready() ? render_math::kOn : render_math::kOff);
  if (!wanted) return forget_sky_views();  // (what changed meanwhile is not in them)
  const bool may = render_math::sky_view_this_frame(sky_views);
  const int due = may ? render_math::sky_view_due(sky_views, eye) : render_math::kNoSkyView;
  if (due != render_math::kNoSkyView) draw_sky_view(due, eye);
  render_math::note_sky_view(sky_views, due, eye);
}

// The depth seen from view `view`, round `eye`, into its tile.
void Renderer::Impl::draw_sky_view(int view, Vec3 eye) {
  const render_math::SkyTile tile = render_math::sky_tile(view);
  const double game_near = rlGetCullDistanceNear();
  const double game_far = rlGetCullDistanceFar();
  begin_sky_tile(sky_atlas, tile);
  BeginMode3D(sky_camera(view, eye));
  send_depth(&DepthUniforms::time, now());
  send_depth(&DepthUniforms::view_position, to_raylib(eye));
  sky_view_matrices[static_cast<std::size_t>(view)] = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  draw_still_objects(eye);
  EndMode3D();
  end_sky_tile(game_near, game_far);
}

// What stands still and looks big enough, without blade fields (the camera's ambient occlusion
// darkens among them).
void Renderer::Impl::draw_still_objects(Vec3 eye) {
  const WithoutBlades without(blades_drawn);
  shadow_casters = render_math::Casters::Held;
  draw_objects(true, eye, kSkySmallestAngle, kSkyLevelBias * level_detail_of(quality).shadow_bias,
               kSkySmallestCopyAngle);
  shadow_casters = render_math::Casters::All;
}

void Renderer::Impl::send_sky_views() {
  const Shader& program = occlusion_shader;
  const SkyViewUniforms& at = occlusion_sky;
  const bool ready = sky_views_ready();
  send(program, at.on, ready ? render_math::kOn : render_math::kOff);
  bind_sky_atlas();  // (its shadow sampler reads a texture compared as it is read, ready or not)
  if (!ready) return;
  const auto rows = view_rows(sky_view_matrices);
  const float meters_of_depth = render_math::kSkyViewDepth - kSkyViewNear;
  const Vector2 bias{kSkyNormalOffset * kSkyTexel, kSkyDepthBias * kSkyTexel / meters_of_depth};
  SetShaderValueV(program, at.views, rows.data(), SHADER_UNIFORM_VEC4, static_cast<int>(rows.size()));
  send(program, at.bias, bias);
  SetShaderValueMatrix(program, at.view_to_world, MatrixInvert(camera_view));
}

void Renderer::Impl::bind_sky_atlas() const {
  if (!loaded(sky_atlas)) return;
  rlActiveTextureSlot(kSkyOcclusionSlot);
  rlEnableTexture(sky_atlas.depth.id);
  rlActiveTextureSlot(0);
}

void Renderer::Impl::forget_sky_views() { sky_views = {}; }

}  // namespace redgem
