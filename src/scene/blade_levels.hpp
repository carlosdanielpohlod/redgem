#pragma once

// How a grass field's levels hand over to each other without popping (render/shaders/grass_blades.hpp
// draws it): toward the next level a level's blades thin out one by one, last first, the others
// widening to cover as much, and its vertices slide onto the next level's fewer segments, so at the
// switch it is drawn as the next level is. The last level thins out to nothing at the field's end.

#include <vector>

#include "scene/blade_look.hpp"

namespace redgem {

// Where a level's thinning starts, as a share of the way from where it is all drawn to the next
// level: nearer, its blades are all there.
inline constexpr float kThinStart = 0.5f;

// A level of a field: its blades, and the distance it takes over at (0 for the nearest).
struct BladeLevel {
  BladeLook look;
  float from = 0.0f;
};

// Sets how each of `levels` (the nearest first, each with fewer blades than the one before) thins
// toward the next, and the last toward `end` over the last `fade` meters (the fade levels cross over
// in, too), and widens each lighter level's blades to cover what the nearest level's cover.
void thin_levels(std::vector<BladeLevel>& levels, float end, float fade);

// Where a level thins when the quality draws scattered copies `reach` as far as they were laid out
// (render_math::thinned_set): toward a switch both ends move in; toward the field's end the
// thinning keeps its length, as the fade does.
struct ThinSpan {
  float from = 0.0f;
  float to = 0.0f;
};
ThinSpan thin_span(const BladeLook& look, float reach);

}  // namespace redgem
