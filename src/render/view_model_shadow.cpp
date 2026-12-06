#include "render/view_model_shadow.hpp"

#include <cmath>

#include "render/local_shadows.hpp"  // kStraightUpOrDown

namespace redgem::render_math {
namespace {

// The sun stands this many reaches back from the eye: the near plane is one reach behind
// everything it sees, the far plane one reach past it.
constexpr float kStandOff = 2.0f;
constexpr float kAcross = 2.0f;  // the picture is a reach on each side of the eye

// Whether the sun stands so straight above (or below) that +Y cannot be its view's up.
bool straight_up_or_down(Vec3 to_sun) { return std::fabs(to_sun.y) > kStraightUpOrDown; }

Vec3 up_for(Vec3 to_sun) { return straight_up_or_down(to_sun) ? Vec3{0.0f, 0.0f, 1.0f} : Vec3::up(); }

}  // namespace

ViewModelSunView view_model_sun_view(Vec3 eye, Vec3 to_sun) {
  ViewModelSunView view;
  view.position = eye + to_sun * (kViewModelReach * kStandOff);
  view.target = eye;
  view.up = up_for(to_sun);
  view.extent = kViewModelReach * kAcross;
  view.near_plane = kViewModelReach * (kStandOff - 1.0f);
  view.far_plane = kViewModelReach * (kStandOff + 1.0f);
  return view;
}

float view_model_shadow_texel_meters() {
  return kViewModelReach * kAcross / static_cast<float>(kViewModelShadowSize);
}

float view_model_shadow_depth_range() { return kViewModelReach * kAcross; }

}  // namespace redgem::render_math
