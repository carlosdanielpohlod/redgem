// Auto exposure's settings and the math its shaders follow (see render/auto_exposure.hpp): what a
// scene's brightness asks for, how the exposure adapts to it over time, and the settings a scene
// and a game's camera give it.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <cstdlib>
#include <string>
#include <vector>

#include "render/auto_exposure.hpp"
#include "render/environment.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr float kFrame = 1.0f / 60.0f;  // seconds
constexpr float kLongWhile = 1000.0f;   // seconds: far past any adaptation
constexpr float kDarkScene = -3.0f;     // EV
constexpr float kBrightScene = 3.0f;    // EV
constexpr std::uint64_t kCamera = 7;    // a camera object's serial
constexpr std::uint64_t kOtherCamera = 8;
constexpr std::uint64_t kScene = 2;  // scenes uploaded so far

// EV: past the default range of scene brightness
constexpr float kAboveBrightest = kBrightestExposureEv + 2.0f;

// The log2 luminance of what is `ev` doublings brighter than middle grey.
float log2_of(float ev) { return kMiddleGreyLog2 + ev; }

// A scene whose mean is `ev` doublings brighter than middle grey, its highlights no brighter.
Metered even_scene(float ev) { return {log2_of(ev), log2_of(ev)}; }

// Where the exposure is after `frames` frames of `seconds` each, from `from` toward `target`.
float after(float from, float target, const AutoExposure& settings, int frames, float seconds = kFrame) {
  float ev = from;
  for (int i = 0; i < frames; ++i) ev = adapted_ev(ev, target, settings, seconds);
  return ev;
}

}  // namespace

TEST_CASE("a scene whose average is middle grey asks for no change, brighter ones for less light") {
  const AutoExposure settings;
  CHECK(target_ev(even_scene(0.0f), settings) == doctest::Approx(0.0f));
  CHECK(target_ev(even_scene(2.0f), settings) == doctest::Approx(2.0f));
  CHECK(exposure_scale(0.0f, 0.0f) == doctest::Approx(1.0f));
  CHECK(exposure_scale(1.0f, 0.0f) == doctest::Approx(0.5f));   // twice as bright: half the light
  CHECK(exposure_scale(-2.0f, 0.0f) == doctest::Approx(4.0f));  // four times as dark: four times the light
  CHECK(exposure_scale(0.0f, 1.0f) == doctest::Approx(2.0f));   // compensation brightens by doublings
}

TEST_CASE("the brightness adapted to stays within the scene's range, and a broken measure asks for none") {
  AutoExposure settings;
  settings.min_ev = -1.0f;
  settings.max_ev = 1.5f;
  CHECK(target_ev(even_scene(kBrightScene), settings) == doctest::Approx(settings.max_ev));
  CHECK(target_ev(even_scene(kDarkScene), settings) == doctest::Approx(settings.min_ev));
  const float broken = std::numeric_limits<float>::quiet_NaN();
  CHECK(target_ev({broken, broken}, settings) == doctest::Approx(0.0f));
  const float endless = -std::numeric_limits<float>::infinity();
  CHECK(target_ev({endless, endless}, settings) == doctest::Approx(0.0f));
  settings.max_ev = -2.0f;  // below the darkest: it is the darkest
  CHECK(target_ev(even_scene(kBrightScene), settings) == doctest::Approx(settings.min_ev));
}

TEST_CASE("highlights past the tone curve's room darken the picture by part of what they pass it by") {
  const AutoExposure settings;
  // A dark forest under a sky: its mean dark, its brightest share far brighter.
  constexpr float kForest = -2.0f;  // EV
  constexpr float kPast = 2.0f;     // EV the sky's highlights pass the room by
  const Metered within{log2_of(kForest), log2_of(kForest + kHighlightRoom)};
  CHECK(target_ev(within, settings) == doctest::Approx(kForest));  // they fit: the mean alone
  const Metered past{log2_of(kForest), log2_of(kForest + kHighlightRoom + kPast)};
  const float darkened = target_ev(past, settings);
  CHECK(darkened == doctest::Approx(kForest + kHighlightGuard * kPast));
  CHECK(darkened > kForest);
  CHECK(darkened < kForest + kPast);  // a part only: the forest is not made black
  // A broken measure of the highlights leaves the mean alone.
  CHECK(target_ev({log2_of(kForest), std::numeric_limits<float>::quiet_NaN()}, settings) == doctest::Approx(kForest));
}

TEST_CASE("the exposure adapts smoothly, faster to light than to the dark, and never overshoots") {
  const AutoExposure settings;                                                     // up 3 a second, down 1
  CHECK(adapted_ev(0.0f, kBrightScene, settings, 0.0f) == doctest::Approx(0.0f));  // no time, no change
  const float brighter = after(0.0f, kBrightScene, settings, 1);
  CHECK(brighter > 0.0f);
  CHECK(brighter < kBrightScene);
  const float darker = after(0.0f, -kBrightScene, settings, 1);
  CHECK(-darker < brighter);  // the same gap darker closes slower
  const float half_second = after(0.0f, kBrightScene, settings, 30);
  CHECK(half_second <= kBrightScene);
  CHECK(half_second == doctest::Approx(kBrightScene * (1.0f - std::exp(-settings.speed_up * 0.5f))).epsilon(0.01));
  CHECK(after(0.0f, kBrightScene, settings, 600) == doctest::Approx(kBrightScene));  // settled in the end
}

TEST_CASE("how far the exposure adapts depends on time, not on how many frames it is cut into") {
  const AutoExposure settings;
  const float sixty = after(0.0f, kDarkScene, settings, 60, kFrame);
  const float thirty = after(0.0f, kDarkScene, settings, 30, 2.0f * kFrame);
  CHECK(sixty == doctest::Approx(thirty).epsilon(1e-4));
}

TEST_CASE("a long stall adapts no further than kLongestAdaptStep, and a speed of 0 never adapts") {
  AutoExposure settings;
  CHECK(adapted_ev(0.0f, kBrightScene, settings, kLongWhile) ==
        doctest::Approx(adapted_ev(0.0f, kBrightScene, settings, kLongestAdaptStep)));
  CHECK(adapted_ev(0.0f, kBrightScene, settings, -1.0f) == doctest::Approx(0.0f));  // a clock set back
  settings.speed_up = 0.0f;
  CHECK(adapted_ev(0.0f, kBrightScene, settings, kLongestAdaptStep) == doctest::Approx(0.0f));
}

TEST_CASE("a cut to another camera or a new scene starts the exposure anew") {
  ExposureHistory history;
  CHECK(starts_anew(history, kCamera, kScene));  // nothing adapted yet
  history = {true, kCamera, kScene, 1.0f};
  CHECK_FALSE(starts_anew(history, kCamera, kScene));
  CHECK(starts_anew(history, kOtherCamera, kScene));
  CHECK(starts_anew(history, kCamera, kScene + 1));
  CHECK(adapt_seconds(history, 1.0f + kFrame) == doctest::Approx(kFrame));
  CHECK(adapt_seconds(history, kLongWhile) == doctest::Approx(kLongestAdaptStep));
  CHECK(adapt_seconds(history, 0.0f) == doctest::Approx(0.0f));  // a clock set back
}

TEST_CASE("the exposure adapts by each frame's time even after the game has run for days") {
  constexpr double kThreeDays = 3.0 * 24.0 * 60.0 * 60.0;  // seconds: a float of them is too coarse
  const ExposureHistory history{true, kCamera, kScene, kThreeDays};
  CHECK(adapt_seconds(history, kThreeDays + kFrame) == doctest::Approx(kFrame));
}

TEST_CASE("what a game's camera sets wins over the scene, and what it leaves follows the scene") {
  AutoExposure scene;
  scene.compensation = 0.5f;
  AutoExposureOverrides camera;
  const AutoExposure same = with_overrides(scene, camera);
  CHECK_FALSE(same.enabled);
  CHECK(same.compensation == doctest::Approx(scene.compensation));
  camera.enabled = true;
  camera.min_ev = kAboveBrightest;  // above the scene's brightest: that is raised to it
  const AutoExposure changed = with_overrides(scene, camera);
  CHECK(changed.enabled);
  CHECK(changed.min_ev == doctest::Approx(kAboveBrightest));
  CHECK(changed.max_ev == doctest::Approx(kAboveBrightest));
  CHECK(changed.speed_up == doctest::Approx(scene.speed_up));
}

TEST_CASE("auto exposure is off unless a scene turns it on") {
  const Environment env = default_environment();
  CHECK_FALSE(env.auto_exposure.enabled);
  CHECK(env.auto_exposure.min_ev == doctest::Approx(kDarkestExposureEv));
  CHECK(env.auto_exposure.max_ev == doctest::Approx(kBrightestExposureEv));
  CHECK(env.auto_exposure.compensation == doctest::Approx(0.0f));
}

TEST_CASE("auto exposure's settings written as a scene's properties read back the same") {
  AutoExposure written;
  written.enabled = true;
  written.min_ev = -6.5f;
  written.max_ev = 2.25f;
  written.speed_up = 4.0f;
  written.speed_down = 0.5f;
  written.compensation = -0.75f;
  PropertyMap props;
  props["environment"] = true;
  write_auto_exposure(written, props);
  const AutoExposure read = environment_from_props(props).auto_exposure;
  CHECK(read.enabled);
  CHECK(read.min_ev == doctest::Approx(written.min_ev));
  CHECK(read.max_ev == doctest::Approx(written.max_ev));
  CHECK(read.speed_up == doctest::Approx(written.speed_up));
  CHECK(read.speed_down == doctest::Approx(written.speed_down));
  CHECK(read.compensation == doctest::Approx(written.compensation));
}

TEST_CASE("a scene's auto exposure settings are held to what makes sense") {
  PropertyMap props;
  props["auto_exposure"] = 1.0;  // a toggle stored as a number, as Blender may
  props["exposure_min_ev"] = -100.0;
  props["exposure_max_ev"] = -200.0;  // below the darkest
  props["exposure_speed_up"] = -1.0;
  props["exposure_speed_down"] = 1e6;                      // there at once anyway
  props["exposure_compensation"] = std::string("bright");  // not a number: the default stays
  const AutoExposure read = environment_from_props(props).auto_exposure;
  CHECK(read.enabled);
  CHECK(read.min_ev == doctest::Approx(-kWidestExposureEv));
  CHECK(read.max_ev == doctest::Approx(read.min_ev));
  CHECK(read.speed_up == doctest::Approx(0.0f));
  CHECK(read.speed_down == doctest::Approx(kFastestExposureSpeed));
  CHECK(read.compensation == doctest::Approx(0.0f));
}

TEST_CASE("leaves let some sunlight through on a clear day, as much as a scene says") {
  CHECK(default_environment().foliage_translucency > 0.0f);
  PropertyMap props;
  props["foliage_translucency"] = 3.0;  // past full: full
  CHECK(environment_from_props(props).foliage_translucency == doctest::Approx(1.0f));
  props["foliage_translucency"] = 0.0;
  CHECK(environment_from_props(props).foliage_translucency == doctest::Approx(0.0f));
}

namespace {

constexpr int kSide = kLuminanceSide;
constexpr float kMiddleEv = 1.0f;  // the picture's middle
constexpr float kEdgeEv = -3.0f;   // around it
constexpr float kSunEv = 14.0f;    // a cell of the sun's disc
constexpr float kQuarter = 0.25f;  // of the picture's width: the middle's half side
constexpr float kNear = 0.05f;     // EV
constexpr std::size_t kCells = static_cast<std::size_t>(kSide) * kSide;
constexpr int kCenter = kSide / 2;

std::size_t cell_at(int x, int y) { return static_cast<std::size_t>(y) * kSide + static_cast<std::size_t>(x); }

bool in_middle(int x, int y) {
  const auto half = static_cast<int>(kSide * kQuarter);
  return std::abs(x - kCenter) < half && std::abs(y - kCenter) < half;
}

// A picture of a bright middle (a quarter of it) in dark surroundings.
std::vector<float> bright_middle() {
  std::vector<float> cells(kCells);
  for (int y = 0; y < kSide; ++y) {
    for (int x = 0; x < kSide; ++x) cells[cell_at(x, y)] = log2_of(in_middle(x, y) ? kMiddleEv : kEdgeEv);
  }
  return cells;
}

float plain_mean(const std::vector<float>& cells) {
  float sum = 0.0f;
  for (const float cell : cells) sum += cell;
  return sum / static_cast<float>(cells.size());
}

}  // namespace

TEST_CASE("the picture's middle counts for more than its edges") {
  CHECK(cell_weight(kCenter, kCenter, kSide) > cell_weight(0, 0, kSide));
  CHECK(cell_weight(0, 0, kSide) >= kEdgeWeight);
  const std::vector<float> cells = bright_middle();
  CHECK(metered_cells(cells, kSide).mean_log2 > plain_mean(cells) + kNear);
}

TEST_CASE("an even picture meters as it is, and a few sun cells or black ones do not swing its mean") {
  std::vector<float> cells(kCells, log2_of(kMiddleEv));
  CHECK(metered_cells(cells, kSide).mean_log2 == doctest::Approx(log2_of(kMiddleEv)));
  cells[cell_at(kCenter, kCenter)] = log2_of(kSunEv);  // the sun, in the middle
  cells[0] = log2_of(kEdgeEv - kSunEv);                // a black corner
  CHECK(metered_cells(cells, kSide).mean_log2 == doctest::Approx(log2_of(kMiddleEv)));
  CHECK(metered_cells(cells, kSide).bright_log2 >= log2_of(kMiddleEv) - kHighlightBinWidth);
}
