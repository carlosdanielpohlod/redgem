// A frame: the camera it is seen from, what is prepared before the picture, and the lit picture.

#include "render/renderer_impl.hpp"
#include <raymath.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "render/render_config.hpp"
#include "scene/camera_ray.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::to_raylib;
using render_math::to_vec3;

bool water_surface(const MaterialDesc& material) { return material.water.enabled; }

bool coated(const MaterialDesc& material) { return material.clearcoat.factor > 0.0f; }

constexpr float kUnsetFov = 0.0f;  // radians: a camera that leaves its field of view to the engine

// Where scenes without a camera are seen from: above and behind the origin, looking at it.
Camera3D default_camera() {
  Camera3D camera{};
  camera.projection = CAMERA_PERSPECTIVE;
  camera.position = {0.0f, config::kDefaultCameraDistance * kHalf, config::kDefaultCameraDistance};
  camera.target = {0.0f, 0.0f, 0.0f};
  camera.up = render_math::kUpAxis;
  camera.fovy = config::kDefaultFovYDegrees;
  return camera;
}

// The picture of several samples a pixel as raylib draws into a target: its framebuffer and size.
RenderTexture2D target_of(const Multisampled& samples) {
  RenderTexture2D target{};
  target.id = samples.framebuffer;
  target.texture.width = samples.width;
  target.texture.height = samples.height;
  return target;
}

// The view model's field of view, in degrees: the main camera's own, else the engine's.
float view_model_fov_of(const Scene& scene) {
  const ObjectId id = scene.main_camera();
  const std::optional<CameraDesc>& lens = id == kNoObject ? std::nullopt : scene.at(id).camera;
  const float fov = lens ? lens->view_model_fov_y_radians : kUnsetFov;
  return fov > 0.0f ? radians_to_degrees(fov) : config::kDefaultViewModelFovYDegrees;
}

// The view model's fill light (color times brightness): the main camera's own, else the engine's.
Vec3 view_model_fill_of(const Scene& scene) {
  const ObjectId id = scene.main_camera();
  const std::optional<CameraDesc>& lens = id == kNoObject ? std::nullopt : scene.at(id).camera;
  return lens ? lens->view_model_fill : Vec3::one() * config::kDefaultViewModelFill;
}

// How far the main camera sees: its own far limit, else the engine's.
float far_plane_of(const Scene& scene) {
  const ObjectId id = scene.main_camera();
  const std::optional<CameraDesc>& lens = id == kNoObject ? std::nullopt : scene.at(id).camera;
  const bool says = lens && lens->far_plane > static_cast<float>(rlGetCullDistanceNear());
  return says ? lens->far_plane : config::kDefaultCameraFar;
}

}  // namespace

// (Kept past the frame: what is drawn over it, as the editor's handles, is measured against its depth.)
void Renderer::Impl::use_far_plane(const Scene& scene) {
  rlSetClipPlanes(rlGetCullDistanceNear(), static_cast<double>(far_plane_of(scene)));
}

Camera3D Renderer::Impl::camera_for(const Scene& scene) const {
  const ObjectId id = scene.main_camera();
  if (id == kNoObject) return default_camera();
  const std::optional<CameraDesc>& lens = scene.at(id).camera;
  // (A shake moves what the camera shows, never the camera.)
  const Transform world = viewed_from(scene.world_transform(id), scene.at(id).camera_shake);
  Camera3D camera{};
  camera.projection = CAMERA_PERSPECTIVE;
  camera.position = to_raylib(world.position);
  camera.target = to_raylib(world.position + world.forward());
  camera.up = to_raylib(world.up());
  const float fov = lens ? lens->fov_y_radians : kUnsetFov;
  camera.fovy = fov > 0.0f ? radians_to_degrees(fov) : config::kDefaultFovYDegrees;
  return camera;
}

// (Where every object is, worked out once: each of the frame's passes (shadows, reflections, the
// view) would otherwise walk every object's chain of parents again. So are its bones.)
void Renderer::Impl::prepare_frame(const Scene& scene, const Camera3D& camera, const Environment& env, float aspect,
                                   const ParticleSystem* particles) {
  SceneLights lights = scene_lights(scene);
  prepare_air(env, camera, lights);
  use_environment(env, camera);
  render_math::world_transforms(scene, worlds);
  render_math::shown_objects(scene, shown);
  ++shadow_frame;  // (counted before the objects: which stand still is told by it)
  slots.used = 0;  // the frame's passes start over in the buffer of what they see
  piece_slots.used = 0;
  view_tan_half_fov = std::tan(camera.fovy * DEG2RAD * kHalf);  // (levels of detail are chosen by it)
  prepare_scene_data(scene, env, to_vec3(camera.position), std::move(lights));
  view_aspect = aspect;
  view_model_fov = view_model_fov_of(scene);
  view_model_fill = view_model_fill_of(scene);
  draw_frame_maps(camera, env, particles);
}

// The pictures the view reads: the sun's shadow map and this frame's face of the reflections.
void Renderer::Impl::draw_frame_maps(const Camera3D& camera, const Environment& env, const ParticleSystem* particles) {
  gpu_timers.begin(GpuPass::Shadows);
  draw_shadow_map(camera, env, particles);
  draw_sky_occlusion(env, to_vec3(camera.position));
  draw_view_model_shadow(to_vec3(camera.position));
  gpu_timers.begin(GpuPass::Reflection);
  capture_reflection_face(camera);
  send(shader, shader.locs[SHADER_LOC_VECTOR_VIEW], camera.position);
}

void Renderer::Impl::prepare_scene_data(const Scene& scene, const Environment& env, Vec3 eye, SceneLights lights) {
  write_frame_texels(scene);
  send_wet_zones(eye);
  gather_decals(scene, eye);
  send_frame_texels();
  apply_lights(std::move(lights), env, eye);
}

void Renderer::Impl::use_environment(const Environment& env, const Camera3D& camera) {
  use_sky_picture(env);
  const bool clearcoat = std::any_of(material_factors.begin(), material_factors.end(), coated);
  const bool water = std::any_of(material_factors.begin(), material_factors.end(), water_surface);
  use_lit_features(
      {sky_light_ready(), env.shadow_softness > 0.0f, clearcoat, water, has_terrains(), air.on, air_starts_away(env)});
  if (water) ensure_water_target();
  send(shader, lit_uniforms.water_ready, render_math::kOff);
  begin_temporal(env, camera);
}

// (A renderer that draws more than one view a frame times each as a frame of its own.)
void Renderer::Impl::draw_timed_passes(const Scene& scene, const Camera3D& camera, const Environment& env, float aspect,
                                       const ParticleSystem* particles, const RenderTexture2D* output) {
  gpu_timers.start_frame();
  gpu_timers.begin(GpuPass::Prepare);
  prepare_frame(scene, camera, env, aspect, particles);
  gpu_timers.begin(GpuPass::Surfaces);
  draw_lit_scene(camera, particles);
  post_process(env, output);
  gpu_timers.finish_frame();
}

void Renderer::Impl::draw_lit_scene(const Camera3D& camera, const ParticleSystem* particles) {
  glow_gathered = false;  // until this frame's particles gather some (a frame may have none)
  const bool sampled = scene_samples.framebuffer != 0;
  BeginTextureMode(sampled ? target_of(scene_samples) : hdr);
  ClearBackground(kBlack);
  begin_camera_view(camera);
  draw_sky(camera);
  draw_world(camera, particles, sampled);
  EndMode3D();
  if (glow_gathered) add_gathered_glow();
  draw_view_model(camera);
  EndTextureMode();
  if (sampled) resolve_samples();
}

// The camera's 3D view, kept (camera_view, camera_clip) for the frame's ambient occlusion, then jittered.
void Renderer::Impl::begin_camera_view(const Camera3D& camera) {
  BeginMode3D(camera);
  camera_view = rlGetMatrixModelview();
  camera_clip = MatrixMultiply(camera_view, rlGetMatrixProjection());
  if (temporal.on) jitter_view();
}

// The opaque and cut-out objects; the index of the first see-through one is returned.
// Depth first only when sampled: with alpha to coverage, a cut-out keeps the card from skipping
// hidden fragments early, and whatever is drawn before what hides it is shaded for nothing; with one
// sample a pixel drawing everything twice costs more than it saves. (The camera's view only: a
// reflection's triangles cost more than its pixels would save.)
std::size_t Renderer::Impl::draw_opaque(Vec3 viewer, bool sampled, bool own_motion) {
  covering = sampled;
  depth_first = sampled;
  if (own_motion) begin_lit_motion();
  begin_screen_shade(screen_shade_view);
  const std::size_t first = draw_objects(false, viewer);
  camera_objects_view = objects_view;
  end_screen_shade();
  if (own_motion) end_lit_motion();
  depth_first = false;
  covering = false;
  return first;
}

// Where the opaque surfaces moved from is written by the lit pass itself where it can, else drawn
// again by the motion pass.
void Renderer::Impl::finish_motion(std::size_t first, Vec3 viewer, bool own_motion) {
  if (own_motion) {
    resolve_lit_motion();
  } else if (temporal.on) {
    draw_motion(first, viewer);
  }
}

// (The particles under the water are drawn with the surfaces, before it: see see_under_water.)
void Renderer::Impl::draw_world(const Camera3D& camera, const ParticleSystem* particles, bool sampled) {
  frame_particles = {particles, camera};
  draw_surfaces(to_vec3(camera.position), sampled);
  frame_particles = {};
  draw_scene_particles(particles, camera);
}

void Renderer::Impl::draw_surfaces(Vec3 viewer, bool sampled) {
  const bool own_motion = motion_in_lit();
  const std::size_t first = draw_opaque(viewer, sampled, own_motion);
  draw_decals();
  gpu_timers.begin(GpuPass::Motion);
  finish_motion(first, viewer, own_motion);
  gpu_timers.begin(GpuPass::SeeThrough);
  camera_see_through = true;  // (the water's copy of the picture is made in it: see see_under_water)
  draw_see_through(first, viewer);
  camera_see_through = false;
  if (motion_needed() && !see_through.empty()) mark_see_through_cover(viewer);
  gpu_timers.begin(GpuPass::Particles);  // (and what is drawn after them: see GpuPass)
}

void Renderer::Impl::draw_scene_particles(const ParticleSystem* particles, const Camera3D& camera) {
  if (particles == nullptr) return;
  draw_particles(*particles, camera);
  if (motion_needed() && has_particles(particles)) mark_particle_cover();
}

void Renderer::Impl::bind_for_the_frame(const Shader& program, int sampler_location, int slot, unsigned int texture) {
  rlEnableShader(program.id);
  rlActiveTextureSlot(slot);
  rlEnableTexture(texture);
  rlSetUniform(sampler_location, &slot, SHADER_UNIFORM_INT, 1);
  rlActiveTextureSlot(0);
}

void Renderer::Impl::bind_cube_for_the_frame(const Shader& program, int sampler_location, int slot,
                                             unsigned int texture) {
  rlEnableShader(program.id);
  rlActiveTextureSlot(slot);
  rlEnableTextureCubemap(texture);
  rlSetUniform(sampler_location, &slot, SHADER_UNIFORM_INT, 1);
  rlActiveTextureSlot(0);
}

bool render_detail::has_particles(const ParticleSystem* system) {
  return system != nullptr && !system->particles().empty();
}

}  // namespace redgem
