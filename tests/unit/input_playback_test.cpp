// Planned input played frame by frame: each event on its own frame, held until the next one, its
// clicks for one frame only; and the same read by a game played in a window.

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <variant>
#include <vector>

#include "project/input_playback.hpp"
#include "project/run_plan.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;

namespace {

constexpr RunScreen kScreen{640.0f, 360.0f};
constexpr long long kFrames = 10;
constexpr float kAcross = 320.0f;

bool left_held(const InputSource& source) {
  return source.mouse().buttons[static_cast<std::size_t>(MouseButton::Left)];
}

// W held from frame 1, with a click on it; nothing from frame 3.
std::vector<RunInput> walk_and_click() {
  RunInput walk;
  walk.frame = 1;
  walk.keys = {Key::W};
  walk.mouse = RunMouse{};
  walk.mouse->at = RunPoint{kAcross, 0.0f};
  walk.mouse->clicks = {MouseButton::Left};
  RunInput stop;
  stop.frame = 3;
  return {walk, stop};
}

std::filesystem::path plan_file(const std::string& text) {
  const std::filesystem::path file = redgem::test::temp_root() / "redgem_input_plan.json";
  std::ofstream(file) << text;
  return file;
}

std::string problem_of(const std::string& text, long long frames = kFrames) {
  const auto read = read_input_plan(plan_file(text), frames);
  const auto* problem = std::get_if<std::string>(&read);
  return problem != nullptr ? *problem : "";
}

}  // namespace

TEST_CASE("planned input holds each event from its frame to the next, and a click for one frame") {
  ScriptedInputSource source;
  InputPlayback playback(walk_and_click());
  playback.advance(source, kScreen);  // frame 0
  CHECK_FALSE(source.is_key_down(Key::W));
  playback.advance(source, kScreen);  // frame 1
  CHECK(source.is_key_down(Key::W));
  CHECK(left_held(source));
  playback.advance(source, kScreen);  // frame 2
  CHECK(source.is_key_down(Key::W));
  CHECK_FALSE(left_held(source));
  playback.advance(source, kScreen);  // frame 3
  CHECK_FALSE(source.is_key_down(Key::W));
  playback.advance(source, kScreen);  // past the last event: nothing changes
  CHECK_FALSE(source.is_key_down(Key::W));
}

TEST_CASE("a game in a window reads planned input, a step further each frame it starts") {
  PlannedInputSource source(walk_and_click());
  source.fit_surface(kScreen.width, kScreen.height);  // frame 0
  CHECK_FALSE(source.is_key_down(Key::W));
  source.fit_surface(kScreen.width, kScreen.height);  // frame 1
  CHECK(source.is_key_down(Key::W));
  CHECK(left_held(source));
  CHECK(source.mouse().x == doctest::Approx(kAcross));
  source.fit_surface(kScreen.width, kScreen.height);  // frame 2
  CHECK_FALSE(left_held(source));
}

TEST_CASE("an input plan is read from its file in frame order, or says what is wrong with it") {
  const auto read = read_input_plan(plan_file(R"([{"frame": 4, "keys": []}, {"frame": 0, "keys": ["w"]}])"), kFrames);
  const auto* events = std::get_if<std::vector<RunInput>>(&read);
  REQUIRE(events != nullptr);
  REQUIRE(events->size() == 2);
  CHECK(events->front().frame == 0);
  CHECK_FALSE(problem_of("{}").empty());
  CHECK_FALSE(problem_of(R"([{"frame": 10, "keys": []}])").empty());  // past the last frame
  CHECK_FALSE(std::holds_alternative<std::vector<RunInput>>(
      read_input_plan(redgem::test::temp_root() / "redgem_no_such_plan.json", kFrames)));
}

TEST_CASE("planned fingers at once work the on-screen controls, a tap for one frame") {
  // The screen is 640 by 360: the on-screen A button sits at about (582, 288).
  const auto read = read_input_plan(plan_file(R"([{"frame": 1, "touches": [{"id": 1, "x": 100, "y": 180},
                                             {"id": 2, "x": 582, "y": 288, "tap": true}]},
                    {"frame": 4, "touches": []}])"),
                                    kFrames);
  const auto* events = std::get_if<std::vector<RunInput>>(&read);
  REQUIRE(events != nullptr);
  ScriptedInputSource source;
  InputPlayback playback(*events);
  const auto a_held = [&source] { return source.gamepad(0).buttons[static_cast<std::size_t>(GamepadButton::A)]; };
  playback.advance(source, kScreen);  // frame 0
  CHECK_FALSE(source.gamepad(0).connected);
  playback.advance(source, kScreen);  // frame 1: the thumb lands and A is tapped
  CHECK(a_held());
  CHECK(left_held(source));
  playback.advance(source, kScreen);  // frame 2: the tap lifts, the thumb stays
  CHECK_FALSE(a_held());
  CHECK(left_held(source));
  playback.advance(source, kScreen);  // frame 3: still held
  CHECK(left_held(source));
  playback.advance(source, kScreen);  // frame 4: every finger up
  CHECK_FALSE(left_held(source));
  CHECK(source.gamepad(0).connected);
}
