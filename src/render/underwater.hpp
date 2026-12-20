#pragma once

// Seeing from under the water: fog, tint and a slow wobble over the picture. How far under the
// surface with its waves is smoothed across a band from just above it to a little under it, so the
// view fades in as the camera goes under instead of switching (the ripples drawn on the waves move
// the surface it sees too; a hard switch would flicker). A camera above the surface keeps a clear picture.

#include "core/math.hpp"

namespace redgem {

inline constexpr float kUnderwaterMinBand = 0.05f;  // meters: how far above the surface the blend starts
inline constexpr float kUnderwaterBand = 0.15f;     // meters under it where the look is whole

struct UnderwaterView {
  bool water = false;            // whether the camera is over or in any water at all
  float depth = 0.0f;            // meters below the surface with its waves (negative above it)
  float band = kUnderwaterBand;  // meters under it where the look is whole
  Vec3 absorption;               // per meter, the surface's material's
};

// How much of the underwater look the picture gets: 0 above the band, 1 below it, smooth between.
float underwater_amount(const UnderwaterView& view);

}  // namespace redgem
