#pragma once

// Grass blades made by the graphics card (Grass.field): a blade mesh's vertices only say which
// blade they belong to and where along it they are, and the vertex shader shapes each blade from
// its look and from a hash of its copy's place and its own number (render/shaders/grass_blades.hpp).
// A mesh whose look has no blades is an ordinary mesh.

namespace redgem {

inline constexpr int kNoBlades = 0;
// A look's numbers when not given (see BladeLook).
inline constexpr float kBladeRadius = 0.5f;
inline constexpr float kShortestBlade = 0.3f;
inline constexpr float kLongestBlade = 0.8f;
inline constexpr float kBladeWidth = 0.012f;
inline constexpr float kBladeTilt = 0.45f;
inline constexpr float kBladeCurl = 1.9f;
inline constexpr float kBladeRootShade = 0.3f;

// How the blades of a blade mesh grow: a copy's blades stand within `radius` meters of its origin,
// each `shortest` to `longest` meters long, `width` meters wide at its root and narrowing to a
// point. A blade leans up to `tilt` radians from upright at its root and curls up to `curl` more
// by its tip. Its color goes from `root_shade` of its picture's at the root to all of it at the
// tip (the clump's own shadow). A lighter level draws fewer blades, each `widen` times as wide.
// Between `thin_from` and `thin_to` meters (a switch between levels, judged as passes judge them,
// when `thins_to_switch`) the blades thin out to `kept` of them, and the segments become
// `next_segments` (0: as they are): see scene/blade_levels.hpp.
struct BladeLook {
  int blades = kNoBlades;
  int segments = 1;
  float radius = kBladeRadius;
  float shortest = kShortestBlade;
  float longest = kLongestBlade;
  float width = kBladeWidth;
  float widen = 1.0f;
  float tilt = kBladeTilt;
  float curl = kBladeCurl;
  float root_shade = kBladeRootShade;
  float thin_from = 0.0f;
  float thin_to = 0.0f;
  bool thins_to_switch = false;
  float kept = 1.0f;
  int next_segments = 0;

  bool any() const { return blades > kNoBlades; }
};

}  // namespace redgem
