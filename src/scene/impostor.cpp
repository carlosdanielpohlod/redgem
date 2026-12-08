#include "scene/impostor.hpp"

namespace redgem {
namespace {

bool power_of_two(int side) { return side > 0 && (side & (side - 1)) == 0; }

bool within_limits(int side) { return side >= kSmallestImpostorAtlas && side <= kLargestImpostorAtlas; }

}  // namespace

bool impostor_atlas_allowed(int side) { return power_of_two(side) && within_limits(side); }

}  // namespace redgem
