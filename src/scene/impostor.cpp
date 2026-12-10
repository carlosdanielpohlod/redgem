#include "scene/impostor.hpp"

#include <algorithm>

namespace redgem {
namespace {

bool power_of_two(int side) { return side > 0 && (side & (side - 1)) == 0; }

bool within_limits(int side) { return side >= kSmallestImpostorAtlas && side <= kLargestImpostorAtlas; }

bool views_within_limits(int views) { return views >= kFewestImpostorViews && views <= kMostImpostorViews; }

bool views_large_enough(int views, int side) { return side / views >= kSmallestImpostorView; }

}  // namespace

bool impostor_atlas_allowed(int side) { return power_of_two(side) && within_limits(side); }

int fitted_impostor_views(int views, int side) {
  return std::clamp(std::min(views, side / kSmallestImpostorView), kFewestImpostorViews, kMostImpostorViews);
}

bool impostor_views_allowed(int views, int side) {
  return views_within_limits(views) && views_large_enough(views, side);
}

}  // namespace redgem
