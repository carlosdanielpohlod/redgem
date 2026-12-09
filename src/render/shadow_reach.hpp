#pragma once

// Where in the sun's view a shadow must fall to be seen: the camera's view volume seen from the
// sun, flattened onto the plane facing it (a shadow falls along the sun's light, so whatever casts
// one onto what the camera sees lies over that outline, wherever along the light). A cascade of
// the sun's shadows the lit shader looks up only for what is in view skips the casters outside it.
// No window and no graphics card needed, so it can be tested.

#include <array>

#include "core/math.hpp"

namespace redgem::render_math {

inline constexpr int kViewCorners = 8;  // four on the near plane, four on the far one

// The camera's view volume: a perspective one, `near` to `far` meters along `forward`.
struct ViewVolume {
  Vec3 position;
  Vec3 forward;
  Vec3 up;
  float tan_half_fov = 0.0f;  // vertical
  float aspect = 1.0f;        // width over height
  float near = 0.0f;
  float far = 0.0f;
};
std::array<Vec3, kViewCorners> view_corners(const ViewVolume& volume);

// One side of the outline across the sun's view: a point (meters along `across` and `up`) is on
// the outline's side when across * x + up * y <= offset.
struct ReachEdge {
  float across = 0.0f;
  float up = 0.0f;
  float offset = 0.0f;
};

// The outline (convex, a side per edge) and `margin` meters around it, where a shadow may be
// looked up for what is in view (the filter and soft edges read around a point). Off (`limited`
// false), every caster may cast into the view.
struct ShadowReach {
  bool limited = false;
  Vec3 across;  // the plane facing the sun: its two axes
  Vec3 up;
  std::array<ReachEdge, kViewCorners> edges{};
  int edge_count = 0;
  float margin = 0.0f;
};
// The reach of the view whose corners are `corners`, the sun toward `to_sun` (unit length).
ShadowReach shadow_reach_of(const std::array<Vec3, kViewCorners>& corners, Vec3 to_sun, float margin);

// Whether a caster in the sphere may cast a shadow into the view.
bool casts_into_view(const ShadowReach& reach, Vec3 center, float radius);
// Whether all of the sphere lies over the reach: every caster in it may cast into the view.
bool wholly_in_reach(const ShadowReach& reach, Vec3 center, float radius);

}  // namespace redgem::render_math
