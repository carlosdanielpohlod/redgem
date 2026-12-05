// The sun's shadow map: the scene's depth as the sun sees it, for the lit shader to look up. One
// picture around where the camera looks, or several cascades (shadow_cascades.hpp), each a tile
// of the map.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <array>
#include <cmath>

#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::Cascade;
using render_math::Cascades;
using render_math::kMaxShadowCascades;
using render_math::kShadowMapSize;
using render_math::kShadowNearPlane;
using render_math::shadow_far_plane;
using render_math::to_vec3;

// The camera as the cascades see it.
render_math::CascadeCamera cascade_camera(const Camera3D& camera, float tan_half_fov, float aspect) {
  return {camera.position, camera.target, Vector3Normalize(Vector3Subtract(camera.target, camera.position)),
          tan_half_fov,    aspect,        static_cast<float>(rlGetCullDistanceNear())};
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
  send(program, at.sun_size, sun_size);
  send(program, at.depth_range, static_cast<float>(shadow_far_plane(cascades) - kShadowNearPlane));
}

}  // namespace

void Renderer::Impl::draw_shadow_map(const Camera3D& camera, const Environment& env, const ParticleSystem* particles) {
  const Vec3 to_sun = normalize(Vec3{-sun_travel.x, -sun_travel.y, -sun_travel.z});
  const float strength = render_math::sun_shadow_strength(to_sun, env.shadows);
  ++shadow_frame;  // (a frame without shadows, too: a far cascade is kept only from the frame just before)
  if (strength > 0.0f) draw_sun_depth(camera, to_sun, env, particles);
  send_shadow_strength(shader, lit_uniforms.shadows, strength);
  send_shadow_strength(particle_shader, particle_uniforms.shadows, strength);
  bind_for_the_frame(shader, lit_uniforms.shadows.map, kShadowTextureSlot, shadow.depth.id);
  draw_local_shadows(to_vec3(camera.position));
}

// The scene's depth as the sun sees it, and the matrices that lead the lit shader into that view.
void Renderer::Impl::draw_sun_depth(const Camera3D& camera, Vec3 to_sun, const Environment& env,
                                    const ParticleSystem* particles) {
  Cascades cascades = render_math::fit_cascades(cascade_camera(camera, view_tan_half_fov, view_aspect), to_sun,
                                                env.shadow_cascades, env.shadow_distance);
  send(depth_shader, depth_uniforms.time, now());
  send(depth_shader, depth_uniforms.view_position, camera.position);
  const double game_near = rlGetCullDistanceNear();
  const double game_far = rlGetCullDistanceFar();
  rlSetClipPlanes(kShadowNearPlane, shadow_far_plane(cascades));
  prepare_particle_shadows(particles, sun_camera(cascades.cascades.front()));
  draw_cascades(cascades, to_vec3(camera.position), to_sun);
  rlSetClipPlanes(game_near, game_far);
  send_cascades(cascades, sun_size_of(env));
}

void Renderer::Impl::draw_cascades(Cascades& cascades, Vec3 viewer, Vec3 to_sun) {
  BeginTextureMode(shadow);
  rlEnableScissorTest();  // (each cascade clears its own tile: a kept one stays)
  for (int i = 0; i < cascades.count; ++i) draw_or_keep_cascade(cascades, i, viewer, to_sun);
  rlDisableScissorTest();
  shadow_nearer_count = 0;
  EndTextureMode();
}

void Renderer::Impl::draw_or_keep_cascade(Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun) {
  const auto at = static_cast<std::size_t>(cascade);
  render_math::KeptCascade& kept = kept_cascades[at];
  if (render_math::keeps_cascade(kept, cascades, cascade, to_sun, shadow_frame)) {
    cascades.cascades[at] = kept.cascade;
    return;
  }
  draw_cascade(cascades, cascade, viewer);
  kept = render_math::kept_cascade(cascades, cascade, to_sun, shadow_frame);
}

// Cascade `cascade` into its tile, cleared first, and its matrix into light_matrices.
void Renderer::Impl::draw_cascade(const Cascades& cascades, int cascade, Vec3 viewer) {
  const Cascade& fitted = cascades.cascades[static_cast<std::size_t>(cascade)];
  const int x = pixels_of(fitted.corner.x);
  const int y = pixels_of(fitted.corner.y);
  const int size = pixels_of(fitted.size);
  rlViewport(x, y, size, size);
  rlScissor(x, y, size, size);
  ClearBackground(kWhite);
  note_nearer_cascades(cascades, cascade);
  light_matrices[static_cast<std::size_t>(cascade)] = draw_depth_from(sun_camera(fitted), viewer);
}

// The casters cascade `cascade` may leave out: those whose shadows fall only where a nearer one
// (drawn before it, its matrix in light_matrices) is looked up.
void Renderer::Impl::note_nearer_cascades(const Cascades& cascades, int cascade) {
  shadow_nearer_count = render_math::leaves_out_nearer(cascade) ? cascade : 0;
  for (int i = 0; i < shadow_nearer_count; ++i) {
    const auto at = static_cast<std::size_t>(i);
    shadow_nearer[at] = render_math::nearer_cascade(cascades, i, light_matrices[at], cascade, wind);
  }
}

Matrix Renderer::Impl::draw_depth_from(const Camera3D& sun_view, Vec3 viewer) {
  BeginMode3D(sun_view);
  const Matrix light_matrix = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  draw_objects(true, viewer);
  draw_particle_shadows(light_matrix);
  EndMode3D();
  return light_matrix;
}

void Renderer::Impl::send_cascades(const Cascades& cascades, float sun_size) {
  send_shadow_cascades(shader, lit_uniforms.shadows, cascades, light_matrices, sun_size);
  send_shadow_cascades(particle_shader, particle_uniforms.shadows, cascades, light_matrices, sun_size);
}

}  // namespace redgem
