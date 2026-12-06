#pragma once

// The view model's own sun shadow (see renderer_view_model.cpp): a small, sharp depth picture of
// the view model alone, seen from the sun, around the eye. The weapon shadows the hands in it, the
// hands the weapon, and each part itself; the world's shadow is still looked up once, at the eye.
// How the sun looks at it is worked out here, with no window and no graphics card, so it can be
// tested.

#include "core/math.hpp"

namespace redgem::render_math {

inline constexpr int kViewModelShadowSize = 2048;  // texels along each side of its picture
// Meters from the eye the view model is held within: what is farther casts no shadow in it.
inline constexpr float kViewModelReach = 1.0f;

// The sun's straight (orthographic) view of the view model: from where, toward where, which way is
// up, how wide its picture is and its clip planes (meters along the sun's light).
struct ViewModelSunView {
  Vec3 position;
  Vec3 target;
  Vec3 up;
  float extent = 0.0f;
  float near_plane = 0.0f;
  float far_plane = 0.0f;
};

// The sun's view of everything within kViewModelReach of `eye`, its light coming from `to_sun`
// (unit length, toward the sun).
ViewModelSunView view_model_sun_view(Vec3 eye, Vec3 to_sun);

// Meters one texel of the view model's shadow covers.
float view_model_shadow_texel_meters();
// Meters between its view's near and far planes.
float view_model_shadow_depth_range();

}  // namespace redgem::render_math
