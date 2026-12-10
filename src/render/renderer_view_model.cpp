// The view model: a first-person weapon or hands (objects with `view_model = true`, and what is
// under them). It is drawn after the world, its depths squeezed in front of all of the world's, so
// it never goes into a wall the player presses against (and the world's depth stays, for ambient
// occlusion, underwater fog and overlays). It has a field of view of its own (Camera.view_model_fov), is lit
// by the sun, in the world's shadows (taken where the eye is, for all of it at once: under a tree's
// shade it is in that shade, pushed through a sunlit wall it is not) and in its own (a small, sharp
// shadow map of it alone around the eye: the weapon shadows the hands, the hands the weapon, each
// part itself), by the light from all around as the world is (the sky and the reflections, darkened
// by its occlusion maps and the camera's ambient occlusion, worked out among its own surfaces), by
// the frame's lamps (in their shadows where the eye is, as the sun's) and a faint fill light from the
// eye (readable in a room with no light; Camera.view_model_fill), and
// casts no shadow on the world (the world's passes leave it out: see `seen`). No frustum culls
// it: it is always in front of the camera.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <algorithm>
#include <vector>

#include "render/shaders/uniforms.hpp"
#include "render/temporal.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::to_vec3;

// The fill light: a point light at the eye (Camera.view_model_fill), reaching a little past arm's length.
constexpr float kFillRange = 3.0f;
constexpr float kNearest = 0.0f;
constexpr float kFarthest = 1.0f;

bool in_view_model(const ObjectSight& sight) { return sight.drawn && sight.view_model; }

// In the view model (casting a shadow, in a depth pass) and within its distance range from the eye
// (a level of detail is one of them): no frustum or size culls it (an empty frustum takes everything).
bool held_in_sight(const ObjectSight& sight, Vec3 viewer, float scale, bool depth_pass) {
  const render_math::View everywhere{{}, viewer};
  const render_math::LevelSpan span = judged_span(sight, scale);
  const bool in_pass = in_view_model(sight) && casts_into(sight.cast_shadow, depth_pass);
  return in_pass && render_math::sighted(everywhere, sight.sight, span.from, span.to);
}

// The sun's straight view of the view model, as raylib's camera.
Camera3D sun_camera(const render_math::ViewModelSunView& sun) {
  Camera3D view{};
  view.projection = CAMERA_ORTHOGRAPHIC;
  view.position = render_math::to_raylib(sun.position);
  view.target = render_math::to_raylib(sun.target);
  view.up = render_math::to_raylib(sun.up);
  view.fovy = sun.extent;
  return view;
}

PointLight fill_light(Vec3 eye, Vec3 color) {
  PointLight fill;
  fill.position = eye;
  fill.color = color;
  fill.range = kFillRange;
  return fill;
}

bool no_fill(Vec3 color) { return color.x <= 0.0f && color.y <= 0.0f && color.z <= 0.0f; }

// The frame's lights (those nearest the eye, the shadowed ones first: their shadows stay theirs),
// and the fill (`fill`: its color, black for none) in place of the last of them (the farthest
// unshadowed one) when there is no room for it.
std::vector<PointLight> view_model_lights(std::vector<PointLight> lights, Vec3 eye, Vec3 fill) {
  if (no_fill(fill)) return lights;
  if (lights.size() >= static_cast<std::size_t>(shaders::kMaxPointLights)) lights.pop_back();
  lights.push_back(fill_light(eye, fill));
  return lights;
}

}  // namespace

// (In a 3D mode of its own: after the world's particles' glow, so glow behind it does not cover it.)
void Renderer::Impl::draw_view_model(const Camera3D& camera) {
  if (!note_view_model_in_frame()) return;
  BeginMode3D(camera);
  set_depth_range(kNearest, kViewModelDepths);
  rlSetMatrixProjection(view_model_projection());  // (EndMode3D puts the world's back)
  const Vec3 viewer = to_vec3(camera.position);
  light_view_model(viewer);
  const std::size_t first = draw_view_model_objects(viewer);
  if (motion_needed()) draw_view_model_motion(first, viewer);
  rlDrawRenderBatchActive();
  set_depth_range(kNearest, kFarthest);
  send(shader, lit_uniforms.shadows.anchor,
       Vector4{0.0f, 0.0f, 0.0f, render_math::kOff});  // (the world's shadows: at each point)
  EndMode3D();
}

bool Renderer::Impl::note_view_model_in_frame() {
  view_model_in_frame = std::any_of(sights.begin(), sights.end(), in_view_model);
  if (!view_model_in_frame) temporal.previous_view_model.reset();  // (back later, it moved from nowhere known)
  return view_model_in_frame;
}

Matrix Renderer::Impl::view_model_lens() const {
  const double near_plane = rlGetCullDistanceNear();
  const double far_plane = rlGetCullDistanceFar();
  return MatrixPerspective(view_model_fov * DEG2RAD, view_aspect, near_plane, far_plane);
}

Matrix Renderer::Impl::view_model_projection() const {
  const Matrix projection = view_model_lens();
  if (!temporal.on) return projection;
  return render_math::jittered(projection, frame_jitter(), hdr.texture.width, hdr.texture.height);
}

// The sun as the world has it, with the world's shadow where the eye is (the view model's parts may
// be through a wall the player presses against, behind it in the world, but are drawn in front of
// it) and its own; the world's point and spot lights nearest the eye, with their shadows where the
// eye is too (the frame's local shadows stay bound: see lit_shadows.hpp's localShadow); and the fill.
void Renderer::Impl::light_view_model(Vec3 viewer) {
  send(shader, lit_uniforms.shadows.anchor, Vector4{viewer.x, viewer.y, viewer.z, render_math::kOn});
  send_view_model_shadow(view_model_shadowed);
  send_lights(frame_sun.direction, frame_sun.color, frame_sun.ambient,
              render_math::pack_point_lights(view_model_lights(frame_lights, viewer, view_model_fill)));
}

// (The camera's ambient occlusion is read where it is now, through its own camera, not jittered: it
// hardly moves on the picture.)
std::size_t Renderer::Impl::draw_view_model_objects(Vec3 viewer) {
  begin_screen_shade(MatrixMultiply(rlGetMatrixModelview(), view_model_lens()));
  batches.start();
  gather_view_model(false, viewer, false);
  gather_view_model(true, viewer, false);
  const std::size_t first = append_slots(slots, batches.slots());
  ObjectPass objects = object_pass(false, render_math::View{});
  draw_batches(first, objects);
  face_forward(objects);
  end_mesh_pass();
  draw_see_through(first, viewer);
  end_screen_shade();
  send_view_model_shadow(false);
  return first;
}

void Renderer::Impl::gather_view_model(bool mirrored, Vec3 viewer, bool depth_pass) {
  const float scale = render_math::kNoLevelBias;  // (as the shader was last sent)
  for (std::size_t slot = 0; slot < sights.size(); ++slot) {
    const ObjectSight& sight = sights[slot];
    if (sight.mirrored == mirrored && held_in_sight(sight, viewer, scale, depth_pass))
      batches.add(sight.mesh, scattered_records + slot, mirrored);
  }
}

// --- Its own shadow -------------------------------------------------------------------------------

// (After the sun's shadow map: the depth shader's time and wind are the frame's.)
void Renderer::Impl::draw_view_model_shadow(Vec3 viewer) {
  view_model_shadowed = view_model_shadow_wanted();
  if (!view_model_shadowed) return;
  const render_math::ViewModelSunView sun =
      render_math::view_model_sun_view(viewer, normalize(Vec3{-sun_travel.x, -sun_travel.y, -sun_travel.z}));
  const double game_near = rlGetCullDistanceNear();
  const double game_far = rlGetCullDistanceFar();
  rlSetClipPlanes(sun.near_plane, sun.far_plane);
  draw_view_model_depth(sun, viewer);
  rlSetClipPlanes(game_near, game_far);
}

// Whether the frame draws the view model's own shadow: there is a view model, the sun casts
// shadows, and the card holds its picture and has a texture unit for it.
bool Renderer::Impl::view_model_shadow_wanted() {
  const bool held = std::any_of(sights.begin(), sights.end(), in_view_model);
  const bool sunlit = sun_shadow_strength > 0.0f && has_texture_units(kViewModelShadowSlot + 1);
  return held && sunlit && ensure_view_model_shadow();
}

void Renderer::Impl::draw_view_model_depth(const render_math::ViewModelSunView& sun, Vec3 viewer) {
  BeginTextureMode(view_model_shadow);
  ClearBackground(kWhite);
  BeginMode3D(sun_camera(sun));
  view_model_light = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  draw_view_model_casters(viewer);
  EndMode3D();
  EndTextureMode();
}

void Renderer::Impl::draw_view_model_casters(Vec3 viewer) {
  send(depth_shader, depth_uniforms.view_position, render_math::to_raylib(viewer));
  send_level_scale(depth_shader, depth_uniforms.levels, render_math::kNoLevelBias);
  batches.start();
  gather_view_model(false, viewer, true);
  gather_view_model(true, viewer, true);
  const std::size_t first = append_slots(slots, batches.slots());
  ObjectPass casters = object_pass(true, render_math::View{});
  draw_batches(first, casters);
  face_forward(casters);
  end_mesh_pass();
}

void Renderer::Impl::send_view_model_shadow(bool on) {
  send(shader, lit_uniforms.view_model_shadow_on, on ? render_math::kOn : render_math::kOff);
  if (!on) return;
  bind_for_the_frame(shader, lit_uniforms.view_model_shadow_map, kViewModelShadowSlot, view_model_shadow.depth.id);
  SetShaderValueMatrix(shader, lit_uniforms.view_model_light, view_model_light);
  send(shader, lit_uniforms.view_model_shadow_texel, render_math::view_model_shadow_texel_meters());
  send(shader, lit_uniforms.view_model_depth_range, render_math::view_model_shadow_depth_range());
}

// Where the view model's surfaces moved from, written as the world's are: in front of the world's
// depths (squeezed as it is drawn), each part hiding what of it is behind. Its depth is written as
// the temporal pass will read this frame's (see motion.hpp's squeezedDepth), so the frames before
// count where it was there in them too: its edges are smoothed as the world's are.
void Renderer::Impl::draw_view_model_motion(std::size_t first, Vec3 viewer) {
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(motion.id);
  ObjectPass pass{begin_mesh_pass(motion_shader, motion_instance_slot), motion_uniforms.skinned,
                  motion_morph_locations(), render_math::AlphaPass::Motion, render_math::View{}};
  rlDisableColorBlend();  // motion is written as it is
  send_motion_frame(viewer);
  send_view_model_motion_view();
  draw_batches(first, pass);
  face_forward(pass);
  end_mesh_pass();
  send(motion_shader, motion_uniforms.view_model_depths, 0.0f);  // (the world's passes: depths as they are)
  rlEnableColorBlend();
  rlEnableFramebuffer(drawing_framebuffer());
}

// (Taken from the camera's 3D view the view model is drawn in. A frame mixed with nothing before
// has no last view: the view model moved nowhere.)
void Renderer::Impl::send_view_model_motion_view() {
  const Matrix now = MatrixMultiply(rlGetMatrixModelview(), view_model_lens());
  const bool known = temporal.history_valid && temporal.previous_view_model.has_value();
  const Matrix before = known ? *temporal.previous_view_model : now;
  SetShaderValueMatrix(motion_shader, motion_uniforms.view_projection, now);
  SetShaderValueMatrix(motion_shader, motion_uniforms.previous_view_projection, before);
  send(motion_shader, motion_uniforms.view_model_depths, kViewModelDepths);
  send(motion_shader, motion_uniforms.depth_projection, temporal.depth_projection);
  temporal.previous_view_model = now;
}

}  // namespace redgem
