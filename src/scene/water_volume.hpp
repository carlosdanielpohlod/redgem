#pragma once

// Where the water is: every water surface fills the world column under its footprint, down to
// whatever ground the level has there (or the next surface below: a pool on a roof over a lake).
// Heights are the undisplaced surface, unless a function says it counts the waves.

#include <optional>
#include <vector>

#include "scene/water_geometry.hpp"

namespace redgem {

// The water over a world column: the highest surface whose footprint covers it.
struct WaterColumn {
  float height = 0.0f;                    // world meters
  const WaterSurface* surface = nullptr;  // good until the surfaces are found again
};

std::optional<WaterColumn> water_column_at(const std::vector<WaterSurface>& surfaces, float x, float z);
// The water a point is in or over: the nearest surface above it in its column, or, with none above,
// the nearest below it.
std::optional<WaterColumn> water_column_over(const std::vector<WaterSurface>& surfaces, Vec3 point);
// Whether a point is below the water surface of its column.
bool water_under(const std::vector<WaterSurface>& surfaces, Vec3 point);
// How far below its column's surface a point is (negative above it), or nothing outside any water.
std::optional<float> water_depth(const std::vector<WaterSurface>& surfaces, Vec3 point);

// The same with the waves on, as they are `seconds` into their clock (scene/water_waves.hpp): the
// surface drawn, which floating bodies ride.
WaterColumn with_waves(WaterColumn calm, float x, float z, double seconds);
std::optional<WaterColumn> waved_column_at(const std::vector<WaterSurface>& surfaces, float x, float z, double seconds);
std::optional<float> waved_depth(const std::vector<WaterSurface>& surfaces, Vec3 point, double seconds);
bool waved_under(const std::vector<WaterSurface>& surfaces, Vec3 point, double seconds);

}  // namespace redgem
