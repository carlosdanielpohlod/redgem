// The sun's shadow map: the scene's depth as the sun sees it, for the lit shader to look up. One
// picture around where the camera looks, or several cascades (shadow_cascades.hpp), each a tile
// of the map.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::Cascade;
using render_math::Cascades;
using render_math::Casters;
using render_math::kMaxShadowCascades;
using render_math::kShadowMapSize;
using render_math::kShadowNearPlane;
using render_math::shadow_far_plane;
using render_math::to_vec3;

// The camera as the cascades see it.
render_math::CascadeCamera cascade_camera(const Camera3D& camera, float tan_half_fov, float aspect) {
  return {camera.position, tan_half_fov, aspect, static_cast<float>(rlGetCullDistanceNear())};
}

// The sun's view only needs the depth range that can hold casters and receivers; a tight range
// keeps depth precise (and the shadow bias small).
constexpr float kShadowTexel = 1.0f / static_cast<float>(kShadowMapSize);  // in texture coordinates
constexpr int kFloatsPerTile = 4;                                          // its corner and its size, twice

// The sun's point of view: straight (no perspective) and wide enough for everything shadowed.
Camera3D sun_camera(const Cascade& cascade) {
  Camera3D sun_view{};
  sun_view.projection = CAMERA_ORTHOGRAPHIC;
  sun_view.fovy = cascade.extent;
  sun_view.target = cascade.view.target;
  sun_view.position = cascade.view.position;
  sun_view.up = cascade.view.up;
  return sun_view;
}

// Whether a kept cascade's tile stays as it is: nothing is drawn over it (`over`), nor was.
bool left_as_is(const render_math::KeptCascade& kept, bool over) { return !over && !kept.overlaid; }

int pixels_of(float uv) { return static_cast<int>(std::lround(uv * static_cast<float>(kShadowMapSize))); }

// How far the sun is across, as the lit shader takes it: the tangent of its apparent radius.
float sun_size_of(const Environment& env) { return std::tan(env.shadow_softness * kHalf); }

// Each cascade's tile (its corner, then its size twice) and texel scale, as the lit shader's arrays.
struct CascadeUniforms {
  std::array<float, kMaxShadowCascades * kFloatsPerTile> tiles{};
  std::array<float, kMaxShadowCascades> scales{};
};

CascadeUniforms cascade_uniforms(const Cascades& cascades) {
  CascadeUniforms values;
  for (std::size_t i = 0; i < static_cast<std::size_t>(cascades.count); ++i) {
    const Cascade& cascade = cascades.cascades[i];
    float* tile = &values.tiles[i * kFloatsPerTile];
    tile[kXOffset] = cascade.corner.x;
    tile[kYOffset] = cascade.corner.y;
    tile[kZOffset] = cascade.size;
    tile[kWOffset] = cascade.size;
    values.scales[i] = render_math::cascade_scale(cascade, cascades.count);
  }
  return values;
}

void send_shadow_strength(const Shader& program, const ShadowUniforms& at, float strength) {
  send(program, at.strength, strength);
  send(program, at.texel, kShadowTexel);
}

void send_shadow_cascades(const Shader& program, const ShadowUniforms& at, const Cascades& cascades,
                          const std::array<Matrix, kMaxShadowCascades>& matrices, float sun_size) {
  const CascadeUniforms values = cascade_uniforms(cascades);
  rlEnableShader(program.id);
  rlSetUniformMatrices(at.matrices, matrices.data(), cascades.count);
  rlDisableShader();
  SetShaderValueV(program, at.tiles, values.tiles.data(), SHADER_UNIFORM_VEC4, cascades.count);
  SetShaderValueV(program, at.scales, values.scales.data(), SHADER_UNIFORM_FLOAT, cascades.count);
  send(program, at.cascades, cascades.count);
  send(program, at.first, 0);
  send(program, at.sun_size, sun_size);
  send(program, at.depth_range, static_cast<float>(shadow_far_plane(cascades) - kShadowNearPlane));
}

}  // namespace

void Renderer::Impl::draw_shadow_map(const Camera3D& camera, const Environment& env, const ParticleSystem* particles) {
  const Vec3 to_sun = normalize(Vec3{-sun_travel.x, -sun_travel.y, -sun_travel.z});
  const float strength = render_math::sun_shadow_strength(to_sun, env.shadows);
  const bool draws_shadows = strength > 0.0f || !local_shadows.empty();
  gather_particle_casters(draws_shadows ? particles : nullptr);
  if (strength > 0.0f)
    draw_sun_depth(camera, to_sun, env);
  else
    forget_kept_cascades();  // (what changes meanwhile is not followed: they are drawn afresh after)
  sun_shadow_strength = strength;
  send_shadow_strength(shader, lit_uniforms.shadows, strength);
  send_shadow_strength(particle_shader, particle_uniforms.shadows, strength);
  bind_for_the_frame(shader, lit_uniforms.shadows.map, kShadowTextureSlot, shadow.depth.id);
  draw_local_shadows(to_vec3(camera.position));
}

// The scene's depth as the sun sees it, and the matrices that lead the lit shader into that view.
void Renderer::Impl::draw_sun_depth(const Camera3D& camera, Vec3 to_sun, const Environment& env) {
  Cascades cascades = render_math::fit_cascades(cascade_camera(camera, view_tan_half_fov, view_aspect), to_sun,
                                                env.shadow_cascades, env.shadow_distance);
  send_depth(&DepthUniforms::time, now());
  send_depth(&DepthUniforms::view_position, camera.position);
  const double game_near = rlGetCullDistanceNear();
  const double game_far = rlGetCullDistanceFar();
  note_view_reach(camera, to_sun, sun_size_of(env));
  rlSetClipPlanes(kShadowNearPlane, shadow_far_plane(cascades));
  lay_out_particle_shadows(sun_camera(cascades.cascades.front()));
  draw_cascades(cascades, to_vec3(camera.position), to_sun);
  rlSetClipPlanes(game_near, game_far);
  whole_cascade = render_math::first_whole_cascade(cascades);
  send_cascades(cascades, sun_size_of(env));
}

// Where the camera sees, across the sun's view, as far as it sees (game clip planes still set). An
// orthographic camera's view is not followed: every cascade draws all its casters.
void Renderer::Impl::note_view_reach(const Camera3D& camera, Vec3 to_sun, float sun_size) {
  shadow_sun_size = sun_size;
  view_reach = {};
  if (camera.projection != CAMERA_PERSPECTIVE) return;
  const render_math::ViewVolume volume{to_vec3(camera.position),
                                       to_vec3(Vector3Subtract(camera.target, camera.position)),
                                       to_vec3(camera.up),
                                       view_tan_half_fov,
                                       view_aspect,
                                       static_cast<float>(rlGetCullDistanceNear()),
                                       static_cast<float>(rlGetCullDistanceFar())};
  view_reach = render_math::shadow_reach_of(render_math::view_corners(volume), to_sun, 0.0f);
}

// Where cascade `cascade`'s casters may be: where the camera sees and as far around as its lookups
// read, when it is looked up only for that; anywhere else.
render_math::ShadowReach Renderer::Impl::reach_of(const Cascades& cascades, int cascade) const {
  if (!render_math::skips_casters_out_of_view(cascades, cascade)) return {};
  render_math::ShadowReach reach = view_reach;
  reach.margin = render_math::reach_margin(cascades, cascade, shadow_sun_size, wind);
  return reach;
}

void Renderer::Impl::draw_cascades(Cascades& cascades, Vec3 viewer, Vec3 to_sun) {
  prepare_held_shadow(cascades);  // (before the shadow map is bound: making a target unbinds it)
  note_cascade_steps(cascades);
  for (int i = 0; i < cascades.count; ++i)
    cascade_level_scales[static_cast<std::size_t>(i)] = render_math::cascade_level_scale(cascades, i);
  BeginTextureMode(shadow);
  rlEnableScissorTest();  // (each cascade clears its own tile: a kept one stays)
  for (int i = 0; i < cascades.count; ++i) draw_or_keep_cascade(cascades, i, viewer, to_sun);
  rlDisableScissorTest();
  shadow_nearer_count = 0;
  EndTextureMode();
}

void Renderer::Impl::draw_or_keep_cascade(Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  const auto at = static_cast<std::size_t>(cascade);
  if (stays_kept(cascades, cascade, to_sun)) {
    keep_cascade(cascades, cascade, viewer, to_sun);
    return;
  }
  cascade_builds[at] = {};  // (begun against a kept one that is gone)
  if (may_keep(cascades, cascade)) {
    draw_kept_cascade(cascades, cascade, viewer, to_sun);
  } else {
    draw_cascade(cascades, cascade, viewer, Casters::All);
    kept_cascades[at] = {};
  }
}

// A kept far cascade shown as it was drawn (or its next, when that is now whole), what moves over it.
void Renderer::Impl::keep_cascade(Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  const Cascades fitted = cascades;  // (the next is drawn aside as the cascades now stand)
  build_part(fitted, cascade, viewer, to_sun);
  use_kept(cascades, cascade);
  draw_over_kept(cascades, cascade, viewer);
}

// The lit shader reads a kept cascade as it was drawn: where it was, through its matrix.
void Renderer::Impl::use_kept(Cascades& cascades, int cascade) {
  const auto at = static_cast<std::size_t>(cascade);
  cascades.cascades[at] = kept_cascades[at].cascade;
  light_matrices[at] = kept_cascades[at].light;
}

void Renderer::Impl::note_cascade_steps(const Cascades& cascades) {
  for (std::size_t i = 0; i < static_cast<std::size_t>(cascades.count); ++i) {
    cascade_steps[i] = Vector3Distance(fitted_before[i], cascades.cascades[i].view.target);
    fitted_before[i] = cascades.cascades[i].view.target;
  }
}

// held_shadow made to hold the far cascades, when there are any.
void Renderer::Impl::prepare_held_shadow(const Cascades& cascades) {
  if (render_math::keepable(cascades, cascades.count - 1)) ensure_held_shadow(cascades.count);
}

// Whether cascade `cascade` may be kept once drawn: a keepable one, with held_shadow made for it.
bool Renderer::Impl::may_keep(const Cascades& cascades, int cascade) const {
  return render_math::keepable(cascades, cascade) && holds_far_cascades(cascades.count);
}

// Whether a far cascade stays as it was drawn: nothing it shows moved, and none of what it holds.
bool Renderer::Impl::stays_kept(const Cascades& cascades, int cascade, Vec3 to_sun) const {
  const render_math::KeptCascade& kept = kept_cascades[static_cast<std::size_t>(cascade)];
  return loaded(held_shadow) && render_math::keeps_cascade(kept, cascades, cascade, {to_sun, wind, shadow_frame}) &&
         !render_math::held_changed(kept, caster_changes);
}

// A far cascade drawn to be kept: what stands still, a copy of that in held_shadow, what moves over it.
void Renderer::Impl::draw_kept_cascade(const Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  render_math::KeptCascade& kept = kept_cascades[static_cast<std::size_t>(cascade)];
  kept = render_math::kept_cascade(cascades, cascade, to_sun, shadow_frame);
  draw_cascade(cascades, cascade, viewer, Casters::Held);
  kept.light = light_matrices[static_cast<std::size_t>(cascade)];
  copy_held_tile(kept.cascade, cascade, true);
  kept.overlaid = draws_over();
  if (kept.overlaid) draw_cascade(cascades, cascade, viewer, Casters::Moving);
}

// What moves, drawn over a copy of what a kept cascade holds (left as it is when nothing moves and
// nothing was drawn over it, or it was just put in place).
void Renderer::Impl::draw_over_kept(const Cascades& cascades, int cascade, Vec3 viewer) {
  render_math::KeptCascade& kept = kept_cascades[static_cast<std::size_t>(cascade)];
  const bool over = draws_over();
  if (left_as_is(kept, over)) return;
  aim_at_tile(kept.cascade);
  copy_held_tile(kept.cascade, cascade, false);
  if (over) draw_cascade(cascades, cascade, viewer, Casters::Moving);
  kept.overlaid = over;
}

bool Renderer::Impl::build_part(const Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  if (!building(cascades, cascade, viewer, to_sun)) return false;
  draw_build_part(cascade);
  return finish_build(cascade);
}

// Whether the next of a kept cascade is being drawn aside: begun before, nothing it holds changed
// since (else begun again), or begun now that it is due.
bool Renderer::Impl::building(const Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  const auto at = static_cast<std::size_t>(cascade);
  CascadeBuild& build = cascade_builds[at];
  if (build.on && render_math::held_changed(build.target, caster_changes)) build = {};
  const bool due = render_math::wants_rebuild(kept_cascades[at], cascades, cascade, wind);
  if (!build.on && due) start_build(cascades, cascade, viewer, to_sun);
  return build.on;
}

// The next of a kept cascade begun: as the cascades stand now, leaving out what the nearer ones
// hold now, seen from `viewer` now, foliage swayed as now.
void Renderer::Impl::start_build(const Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  const auto at = static_cast<std::size_t>(cascade);
  CascadeBuild& build = cascade_builds[at];
  build.parts = render_math::build_parts(kept_cascades[at], wind, cascade_steps[at]);
  build.viewer = viewer;
  build.time = now();
  build.target = render_math::kept_cascade(cascades, cascade, to_sun, shadow_frame);
  note_nearer_cascades(cascades, cascade);
  build.nearer = shadow_nearer;
  build.nearer_count = shadow_nearer_count;
  build.part = 0;
  build.on = true;
}

// One share of what stands still drawn into the next's square of build_shadow (cleared first).
void Renderer::Impl::draw_build_part(int cascade) {
  CascadeBuild& build = cascade_builds[static_cast<std::size_t>(cascade)];
  aim_at_build_square(cascade);
  if (build.part == 0) ClearBackground(kWhite);
  shadow_nearer = build.nearer;
  shadow_nearer_count = build.nearer_count;
  shadow_casters = Casters::Held;
  shadow_share = {build.part, build.parts};
  send_depth(&DepthUniforms::time, build.time);
  build.target.light = draw_depth_from(sun_camera(build.target.cascade), build.viewer,
                                       cascade_level_scales[static_cast<std::size_t>(cascade)]);
  send_depth(&DepthUniforms::time, now());
  shadow_casters = Casters::All;
  shadow_share = {};
  rlEnableFramebuffer(shadow.id);
}

void Renderer::Impl::aim_at_build_square(int cascade) {
  const DepthSquare square = far_square(build_shadow, cascade);
  const int size = build_shadow.texture.height;
  rlEnableFramebuffer(build_shadow.id);
  rlViewport(square.x, square.y, size, size);
  rlScissor(square.x, square.y, size, size);
}

// A whole next put in the kept one's place: copied into held_shadow, to be copied into the map.
bool Renderer::Impl::finish_build(int cascade) {
  const auto at = static_cast<std::size_t>(cascade);
  CascadeBuild& build = cascade_builds[at];
  if (++build.part < build.parts) return false;
  rlDisableScissorTest();
  copy_depth_square(far_square(build_shadow, cascade), far_square(held_shadow, cascade), build_shadow.texture.height);
  rlEnableFramebuffer(shadow.id);
  rlEnableScissorTest();
  kept_cascades[at] = build.target;
  kept_cascades[at].overlaid = true;  // (the map's tile still holds the one before: copied over it)
  build = {};
  return true;
}

// Whether anything may be drawn over a kept cascade: some object moves, or a particle casts a shadow.
bool Renderer::Impl::draws_over() const { return moving_casters || !particle_shadow_layout.runs.empty(); }

// Cascade `cascade` into its tile, cleared first unless what moves is drawn over it, and its matrix
// into light_matrices.
void Renderer::Impl::draw_cascade(const Cascades& cascades, int cascade, Vec3 viewer, Casters casters) {
  const Cascade& fitted = cascades.cascades[static_cast<std::size_t>(cascade)];
  aim_at_tile(fitted);
  if (casters != Casters::Moving) ClearBackground(kWhite);
  note_nearer_cascades(cascades, cascade);
  shadow_casters = casters;
  shadow_reach = reach_of(cascades, cascade);
  const auto at = static_cast<std::size_t>(cascade);
  light_matrices[at] = draw_depth_from(sun_camera(fitted), viewer, cascade_level_scales[at]);
  shadow_casters = Casters::All;
  shadow_reach = {};
}

void Renderer::Impl::aim_at_tile(const Cascade& cascade) {
  const int x = pixels_of(cascade.corner.x);
  const int y = pixels_of(cascade.corner.y);
  const int size = pixels_of(cascade.size);
  rlViewport(x, y, size, size);
  rlScissor(x, y, size, size);
}

void Renderer::Impl::copy_held_tile(const Cascade& cascade, int index, bool to_held) {
  const int size = pixels_of(cascade.size);
  const DepthSquare tile{shadow.id, pixels_of(cascade.corner.x), pixels_of(cascade.corner.y)};
  const DepthSquare held = far_square(held_shadow, index);
  rlDisableScissorTest();  // (the tile's would cut the copy into held_shadow)
  copy_depth_square(to_held ? tile : held, to_held ? held : tile, size);
  rlEnableFramebuffer(shadow.id);
  rlEnableScissorTest();
}

DepthSquare Renderer::Impl::far_square(const RenderTexture2D& target, int cascade) const {
  return {target.id, (cascade - render_math::kSoftShadowCascades) * target.texture.height, 0};
}

// The casters cascade `cascade` may leave out: those whose shadows fall only where a nearer one
// that draws all its casters (drawn before it, its matrix in light_matrices) is looked up.
void Renderer::Impl::note_nearer_cascades(const Cascades& cascades, int cascade) {
  const int first = render_math::first_whole_cascade(cascades);  // (those before hold only what is in view)
  shadow_nearer_count = render_math::leaves_out_nearer(cascade) ? std::max(cascade - first, 0) : 0;
  for (int i = 0; i < shadow_nearer_count; ++i) {
    const int nearer = first + i;
    shadow_nearer[static_cast<std::size_t>(i)] =
        render_math::nearer_cascade(cascades, nearer, light_matrices[static_cast<std::size_t>(nearer)], cascade, wind);
  }
}

Matrix Renderer::Impl::draw_depth_from(const Camera3D& sun_view, Vec3 viewer, float level_scale) {
  BeginMode3D(sun_view);
  const Matrix light_matrix = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  draw_objects(true, viewer, kUsualDetail, level_detail_of(quality).shadow_bias * level_scale);
  if (shadow_casters != Casters::Held) draw_particle_shadows(light_matrix);
  EndMode3D();
  return light_matrix;
}

void Renderer::Impl::send_cascades(const Cascades& cascades, float sun_size) {
  send_shadow_cascades(shader, lit_uniforms.shadows, cascades, light_matrices, sun_size);
  send_shadow_cascades(particle_shader, particle_uniforms.shadows, cascades, light_matrices, sun_size);
}

}  // namespace redgem
