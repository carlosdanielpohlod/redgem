#pragma once

// Auto exposure (eye adaptation): the picture is brightened in the dark and darkened in bright
// light, slowly, as eyes adapt. Each frame the graphics card measures the scene's average
// brightness (the mean of the log2 of each pixel's luminance, so that a few very bright pixels do
// not darken everything), and the exposure moves toward what makes that average a middle grey.
// The middle of the picture counts for more than its edges (center-weighted metering, where the
// player looks), and the darkest and brightest few cells are left out of the mean (a black
// tunnel's mouth, the sun's disc), so neither swings it.
// It also measures how bright the brightest share of the picture is, and darkens the picture by
// part of what that share would pass the tone curve's room by: a bright sky seen through a dark
// forest keeps its clouds instead of turning white.
// Brightness is counted in EV, steps of a doubling: EV 0 is a scene whose average is middle grey,
// EV 1 one twice as bright. The settings and the math the shaders follow are here; no window and
// no graphics card needed, so they can be tested.

#include <cstdint>
#include <optional>
#include <vector>

namespace redgem {

// What a scene asks of auto exposure (environment properties, see environment.hpp).
inline constexpr float kDarkestExposureEv = -4.0f;   // EV: darker scenes are left dark
inline constexpr float kBrightestExposureEv = 4.0f;  // EV: brighter scenes are left bright
// The furthest any EV setting (range, compensation) goes either way: a moonless night to the sun.
inline constexpr float kWidestExposureEv = 16.0f;
// Per second: how fast the exposure closes its gap to the scene's brightness. When the scene got
// brighter (EV up) eyes adapt fast; when it got darker (EV down), slowly.
inline constexpr float kExposureSpeedUp = 3.0f;
inline constexpr float kExposureSpeedDown = 1.0f;
inline constexpr float kNoExposureSpeed = 0.0f;         // it never adapts
inline constexpr float kFastestExposureSpeed = 100.0f;  // per second: past this it is there at once anyway

struct AutoExposure {
  bool enabled = false;                   // off: the environment's `exposure` alone, as before
  float min_ev = kDarkestExposureEv;      // the darkest scene brightness it adapts to
  float max_ev = kBrightestExposureEv;    // the brightest
  float speed_up = kExposureSpeedUp;      // per second, when the scene got brighter (0: it never adapts)
  float speed_down = kExposureSpeedDown;  // per second, when the scene got darker
  float compensation = 0.0f;              // EV the adapted picture is brightened by (negative: darkened)
};

// What a game's camera changes of the scene's settings (Camera.auto_exposure and the others in
// Ruby): what it leaves empty follows the scene.
struct AutoExposureOverrides {
  std::optional<bool> enabled;
  std::optional<float> min_ev;
  std::optional<float> max_ev;
  std::optional<float> speed_up;
  std::optional<float> speed_down;
  std::optional<float> compensation;
};

// The scene's settings with what the camera changes. The brightest is never below the darkest.
AutoExposure with_overrides(AutoExposure settings, const AutoExposureOverrides& overrides);

namespace render_math {

// log2 of middle grey: the average a picture is exposed for.
inline constexpr float kMiddleGreyLog2 = -2.473931f;  // log2(0.18)
// The highlights: the brightest kHighlightShare of the picture's cells should sit no more than
// kHighlightRoom EV above middle grey, where the tone curves still show detail. The exposure
// darkens by kHighlightGuard of what they pass that by: not all of it, or a forest seen against
// the sky would turn black.
inline constexpr float kHighlightShare = 0.05f;  // HIGHLIGHT_SHARE
inline constexpr float kHighlightRoom = 2.5f;    // HIGHLIGHT_ROOM, EV
inline constexpr float kHighlightGuard = 0.7f;   // HIGHLIGHT_GUARD
// How the adaptation shader counts its cells' brightness to find the highlights: in bins of
// kHighlightBinWidth log2 luminance from kHighlightBinLow, kHighlightBins of them.
inline constexpr int kHighlightBins = 64;          // HIGHLIGHT_BINS
inline constexpr float kHighlightBinLow = -16.0f;  // HIGHLIGHT_BIN_LOW
inline constexpr float kHighlightBinWidth = 0.5f;  // HIGHLIGHT_BIN_WIDTH

// What the graphics card measured of a picture: the mean log2 luminance of its cells, and the
// log2 luminance its brightest kHighlightShare reaches.
struct Metered {
  float mean_log2 = kMiddleGreyLog2;
  float bright_log2 = kMiddleGreyLog2;
};
// Center-weighted metering: a cell counts by how near the picture's middle it is, from all of it
// there to kEdgeWeight at a corner, falling as a bell of kMeteringSpread of the way to a corner.
inline constexpr float kEdgeWeight = 0.15f;      // EDGE_WEIGHT
inline constexpr float kMeteringSpread = 0.45f;  // METERING_SPREAD
// The mean leaves out the darkest kDarkClip and the brightest kBrightClip of the weighted cells,
// found by the same bins as the highlights (a bin's cells are all in or all out).
inline constexpr float kDarkClip = 0.05f;    // DARK_CLIP
inline constexpr float kBrightClip = 0.02f;  // BRIGHT_CLIP

// How much the cell at `x`, `y` of a target `side` cells across counts in the mean.
float cell_weight(int x, int y, int side);
// What the adaptation shader measures of a target's cells (`side` by `side` log2 luminances, row
// by row): the weighted mean of those between the clips, and the highlights' log2 luminance.
Metered metered_cells(const std::vector<float>& cells, int side);

// The longest step the exposure adapts by in one frame, in seconds: a long stall (loading) must
// not jump it.
inline constexpr float kLongestAdaptStep = 0.25f;
// Texels along each side of the small target the picture's brightness is measured into, cell by
// cell, before it is averaged.
inline constexpr int kLuminanceSide = 32;

// The brightness of a scene measured as `metered`: its mean, darkened for its highlights (see
// kHighlightRoom), held to the settings' range. What the exposure adapts toward.
float target_ev(const Metered& metered, const AutoExposure& settings);
// The brightness the exposure is adapted to after `seconds` more (held to kLongestAdaptStep),
// from `current` toward `target`: it closes the same share of the gap every moment, at the
// settings' speed up when the scene got brighter and down when it got darker.
float adapted_ev(float current, float target, const AutoExposure& settings, float seconds);
// What the picture's light is multiplied by, adapted to `ev`: middle grey at EV 0 stays as it is,
// and `compensation` brightens it by that many doublings.
float exposure_scale(float ev, float compensation);

// What the exposure was adapted from, frame to frame: whether it was at all, through which camera
// object (its serial), in which uploaded scene, and when (the renderer's clock, in seconds).
struct ExposureHistory {
  bool adapted = false;
  std::uint64_t viewer = 0;
  std::uint64_t scene = 0;
  double time = 0.0;  // in double: a float of seconds is too coarse for a frame after a day or so
};
// Whether this frame's exposure is set straight to the scene's brightness instead of adapting to
// it: nothing was adapted yet, or the picture is of another camera or another scene (a cut).
bool starts_anew(const ExposureHistory& history, std::uint64_t viewer, std::uint64_t scene);
// The seconds the exposure adapts by this frame: since the last one, never below none (a clock set
// back) nor above kLongestAdaptStep.
float adapt_seconds(const ExposureHistory& history, double now);

}  // namespace render_math
}  // namespace redgem
