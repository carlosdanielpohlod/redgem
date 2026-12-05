// The view model: a first-person weapon or hands (objects with `view_model = true`, and what is
// under them). It is drawn after the world, its depths squeezed in front of all of the world's, so
// it never goes into a wall the player presses against (and the world's depth stays, for ambient
// occlusion, underwater fog and overlays). It has a field of view of its own (Camera.view_model_fov), is lit
// by the sun, in the world's shadows (taken where the eye is, for all of it at once: under a tree's
// shade it is in that shade, pushed through a sunlit wall it is not), by the frame's lamps and a
// fill light from the eye (readable indoors), and
// casts no shadow on the world (the world's passes leave it out: see `seen`). No frustum culls
// it: it is always in front of the camera.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <algorithm>
#include <vector>

#include "render/temporal.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::to_vec3;

// The fill light: a white point light at the eye, reaching a little past arm's length.
constexpr float kFillIntensity = 0.08f;
constexpr float kFillRange = 3.0f;
constexpr int kNoLocalShadows = 0;
// The share of the depth buffer, at its near end, the view model's depths are squeezed into. The
// world's are behind it but for what is closer to the eye than a thousandth of the near distance
// past the near plane (and is clipped about there anyway).
constexpr float kNearest = 0.0f;
constexpr float kViewModelDepths = 0.001f;
constexpr float kFarthest = 1.0f;

bool in_view_model(const ObjectSight& sight) { return sight.drawn && sight.view_model; }

// In the view model and within its distance range from the eye (a level of detail is one of them):
// no frustum or size culls it (an empty frustum takes everything).
bool held_in_sight(const ObjectSight& sight, Vec3 viewer, float scale) {
  const render_math::View everywhere{{}, viewer};
  const render_math::LevelSpan span = judged_span(sight, scale);
  return in_view_model(sight) && render_math::sighted(everywhere, sight.sight, span.from, span.to);
}

PointLight fill_light(Vec3 eye) {
  PointLight fill;
  fill.position = eye;
  fill.color = Vec3::one() * kFillIntensity;
  fill.range = kFillRange;
  return fill;
}

// The frame's lights (those nearest the eye, the shadowed ones first), and the fill in place of the
// last of them (the farthest unshadowed one) when there is no room for it.
std::vector<PointLight> view_model_lights(std::vector<PointLight> lights, Vec3 eye) {
  if (lights.size() >= static_cast<std::size_t>(shaders::kMaxPointLights)) lights.pop_back();
  lights.push_back(fill_light(eye));
  return lights;
}

}  // namespace

// (In a 3D mode of its own: after the world's particles' glow, so glow behind it does not cover it.)
void Renderer::Impl::draw_view_model(const Camera3D& camera) {
  if (std::none_of(sights.begin(), sights.end(), in_view_model)) return;
  BeginMode3D(camera);
  set_depth_range(kNearest, kViewModelDepths);
  rlSetMatrixProjection(view_model_projection());  // (EndMode3D puts the world's back)
  const Vec3 viewer = to_vec3(camera.position);
  light_view_model(viewer);
  const std::size_t first = draw_view_model_objects(viewer);
  if (motion_needed()) mark_view_model_cover(first, viewer);
  rlDrawRenderBatchActive();
  set_depth_range(kNearest, kFarthest);
  send(shader, lit_uniforms.shadows.anchor,
       Vector4{0.0f, 0.0f, 0.0f, render_math::kOff});  // (the world's shadows: at each point)
  EndMode3D();
}

Matrix Renderer::Impl::view_model_projection() const {
  const double near_plane = rlGetCullDistanceNear();
  const double far_plane = rlGetCullDistanceFar();
  const Matrix projection = MatrixPerspective(view_model_fov * DEG2RAD, view_aspect, near_plane, far_plane);
  if (!temporal.on) return projection;
  return render_math::jittered(projection, render_math::jitter_of(temporal.frame), hdr.texture.width,
                               hdr.texture.height);
}

// The sun as the world has it, with its shadow where the eye is (the view model's parts may be
// through a wall the player presses against, behind it in the world, but are drawn in front of it);
// the world's point and spot lights nearest the eye, without their shadows; and the fill.
void Renderer::Impl::light_view_model(Vec3 viewer) {
  send(shader, lit_uniforms.shadows.anchor, Vector4{viewer.x, viewer.y, viewer.z, render_math::kOn});
  send(shader, lit_uniforms.local_shadow_count, kNoLocalShadows);
  send_lights(frame_sun.direction, frame_sun.color, frame_sun.ambient,
              render_math::pack_point_lights(view_model_lights(frame_lights, viewer)));
}

std::size_t Renderer::Impl::draw_view_model_objects(Vec3 viewer) {
  batches.start();
  gather_view_model(false, viewer);
  gather_view_model(true, viewer);
  const std::size_t first = append_slots(slots, batches.slots());
  ObjectPass objects = object_pass(false, render_math::View{});
  draw_batches(first, objects);
  face_forward(objects);
  end_mesh_pass();
  draw_see_through(first, viewer);
  return first;
}

void Renderer::Impl::gather_view_model(bool mirrored, Vec3 viewer) {
  const float scale = render_math::kNoLevelBias;  // (as the lit shader was last sent)
  for (std::size_t slot = 0; slot < sights.size(); ++slot) {
    const ObjectSight& sight = sights[slot];
    if (sight.mirrored == mirrored && held_in_sight(sight, viewer, scale))
      batches.add(sight.mesh, scattered_records + slot, mirrored);
  }
}

// (Over the world's depth, which it is in front of whatever that says.)
void Renderer::Impl::mark_view_model_cover(std::size_t first, Vec3 viewer) {
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(motion.id);
  ObjectPass pass{begin_mesh_pass(motion_shader, motion_instance_slot), motion_uniforms.skinned,
                  motion_morph_locations(), render_math::AlphaPass::Cover, render_math::View{}};
  blend_cover();
  rlDisableDepthTest();
  send_motion_frame(viewer);
  draw_batches(first, pass);
  face_forward(pass);
  end_mesh_pass();
  rlEnableDepthTest();
  rlColorMask(true, true, true, true);
  rlSetBlendMode(BLEND_ALPHA);
  rlEnableFramebuffer(drawing_framebuffer());
}

}  // namespace redgem
