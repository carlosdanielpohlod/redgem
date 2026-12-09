// Reflections: the camera's surroundings, captured one cube face per frame into a panorama the
// lit shader reflects.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <algorithm>

#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::kCubeFaces;
using render_math::to_vec3;

constexpr float kRightAngle = 90.0f;         // degrees: the field of view of one cube face
constexpr float kMinReflectedAngle = 0.03f;  // radians: only sizeable things are worth reflecting
// Scattered copies smaller than this (radians: radius over distance) are left out of reflections.
// Grass is most of a reflection's triangles, and past a few meters it changes next to nothing in a
// face 256 pixels across; trees and rocks, larger, stay in it farther out. Past 0.05 a pond ringed by
// a meadow loses the green it reflects.
constexpr float kMinReflectedCopyAngle = 0.05f;
constexpr int kPanoramaMipsWanted = 1;  // rlGenTextureMipmaps answers how many levels it made

// Leaves blade fields out of what is drawn while it lives.
class WithoutBlades {
 public:
  explicit WithoutBlades(bool& drawn) : drawn_(drawn) { drawn_ = false; }
  ~WithoutBlades() { drawn_ = true; }
  WithoutBlades(const WithoutBlades&) = delete;
  WithoutBlades& operator=(const WithoutBlades&) = delete;
  WithoutBlades(WithoutBlades&&) = delete;
  WithoutBlades& operator=(WithoutBlades&&) = delete;

 private:
  bool& drawn_;
};

// What `eye` sees in the direction of one cube face.
Camera3D face_view(const render_math::CubeFace& face, Vector3 eye) {
  Camera3D view{};
  view.projection = CAMERA_PERSPECTIVE;
  view.fovy = kRightAngle;
  view.position = eye;
  view.target = Vector3Add(eye, face.forward);
  view.up = face.up;
  return view;
}

}  // namespace

// A face of the cube when one is due (render_math::captures_face); the panorama is read either way.
void Renderer::Impl::capture_reflection_face(const Camera3D& camera) {
  const Vector3 eye = render_math::reflection_eye(camera.position);
  ++frames_since_face;
  const float speed = render_math::eye_speed(Vector3Distance(eye, face_eye), now() - face_time);
  if (render_math::captures_face({faces_captured, frames_since_face, speed})) capture_face(eye);
  send(shader, lit_uniforms.reflection_strength, render_math::reflection_strength(faces_captured));
  bind_for_the_frame(shader, lit_uniforms.reflection_map, kReflectionTextureSlot, panorama.texture.id);
}

void Renderer::Impl::capture_face(Vector3 eye) {
  const render_math::CubeFace& face = render_math::kCubeFaceViews[next_face];
  draw_surroundings(face, eye);
  copy_face_to_panorama(face);
  blur_panorama_levels();
  next_face = render_math::face_after(next_face);
  faces_captured = std::min(faces_captured + 1, kCubeFaces);
  frames_since_face = 0;
  face_eye = eye;
  face_time = now();
}

// What is around `eye` in the direction of one cube face: the sky and the sizeable objects, their
// see-through parts too.
void Renderer::Impl::draw_surroundings(const render_math::CubeFace& face, Vector3 eye) {
  const Camera3D view = face_view(face, eye);
  BeginTextureMode(reflection_face);
  ClearBackground(kBlack);
  BeginMode3D(view);
  draw_sky(view);
  send(shader, lit_uniforms.shadows.first, whole_cascade);  // (looking all around)
  draw_see_through(draw_reflected_objects(eye), to_vec3(eye));
  send(shader, lit_uniforms.shadows.first, 0);
  EndMode3D();
  EndTextureMode();
}

// The sizeable objects around `eye`, without blade fields: a face 256 pixels across shows nothing of
// single blades, and the ground's green under them stands in for them. The index of the first
// see-through one is returned.
std::size_t Renderer::Impl::draw_reflected_objects(Vector3 eye) {
  const WithoutBlades without(blades_drawn);
  return draw_objects(false, to_vec3(eye), kMinReflectedAngle, level_detail_of(quality).reflection_bias,
                      kMinReflectedCopyAngle);
}

void Renderer::Impl::copy_face_to_panorama(const render_math::CubeFace& face) {
  const render_math::FaceAxes axes = render_math::face_axes(face);
  const Vector2 size{static_cast<float>(panorama.texture.width), static_cast<float>(panorama.texture.height)};
  rlDisableColorBlend();  // each face replaces its part of the panorama
  BeginTextureMode(panorama);
  BeginShaderMode(panorama_shader);
  send(panorama_shader, shaders::kFaceForward, face.forward);
  send(panorama_shader, shaders::kFaceRight, axes.right);
  send(panorama_shader, shaders::kFaceUp, axes.up);
  send(panorama_shader, shaders::kTargetSize, size);
  draw_full(reflection_face, panorama.texture.width, panorama.texture.height);
  EndShaderMode();
  EndTextureMode();
  rlEnableColorBlend();
}

// Blurrier levels of the panorama, for rougher surfaces.
void Renderer::Impl::blur_panorama_levels() {
  rlEnableTexture(panorama.texture.id);
  int mipmaps = kPanoramaMipsWanted;
  rlGenTextureMipmaps(panorama.texture.id, panorama.texture.width, panorama.texture.height, panorama.texture.format,
                      &mipmaps);
  rlTextureParameters(panorama.texture.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_MIP_LINEAR);
  rlTextureParameters(panorama.texture.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
  rlDisableTexture();
}

}  // namespace redgem
