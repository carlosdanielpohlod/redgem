// One event of `redgem run --input`: what it reads (keys, mouse, gamepads, fingers on the screen)
// and refuses, and what it holds on the input the game reads.

#include <doctest/doctest.h>

#include <string>

#include <nlohmann/json.hpp>

#include "project/run_input.hpp"

using namespace redgem;
using namespace redgem::tools;
using Json = nlohmann::json;

namespace {

constexpr long long kFrames = 10;
constexpr RunScreen kScreen{640.0f, 360.0f};

// The event `text` reads as; fails the test when it is refused.
RunInput event_of(const std::string& text) {
  RunInput event;
  const std::string problem = read_run_input(Json::parse(text), kFrames, event);
  REQUIRE_MESSAGE(problem.empty(), problem);
  return event;
}

// Why `text` is refused (empty when it is not).
std::string problem_of(const std::string& text) {
  RunInput event;
  return read_run_input(Json::parse(text), kFrames, event);
}

bool held(const ScriptedInputSource& source, MouseButton button) {
  return source.mouse().buttons[static_cast<std::size_t>(button)];
}

bool pad_held(const ScriptedInputSource& source, std::size_t pad, GamepadButton button) {
  return source.gamepad(pad).buttons[static_cast<std::size_t>(button)];
}

float pad_axis(const ScriptedInputSource& source, std::size_t pad, GamepadAxis axis) {
  return source.gamepad(pad).axes[static_cast<std::size_t>(axis)];
}

}  // namespace

TEST_CASE("a run event reads the keys it holds, as before") {
  const RunInput event = event_of(R"({"frame": 3, "keys": ["w", "space"]})");
  CHECK(event.frame == 3);
  CHECK(event.keys.size() == 2);
  CHECK_FALSE(event.mouse);
  CHECK(event.pads.empty());
  CHECK_FALSE(event.touch);
  CHECK_FALSE(event.touches);
}

TEST_CASE("a run event reads the mouse: where it goes, buttons held and clicked, the wheel") {
  const RunInput event =
      event_of(R"({"frame": 0, "mouse": {"x": 120, "y": 45.5, "buttons": ["left"], "click": ["right"], "wheel": -2}})");
  REQUIRE(event.mouse);
  REQUIRE(event.mouse->at);
  CHECK(event.mouse->at->x == doctest::Approx(120.0));
  CHECK(event.mouse->at->y == doctest::Approx(45.5));
  CHECK_FALSE(event.mouse->at->normalized);
  CHECK(event.mouse->buttons == std::vector<MouseButton>{MouseButton::Left});
  CHECK(event.mouse->clicks == std::vector<MouseButton>{MouseButton::Right});
  CHECK(event.mouse->wheel == doctest::Approx(-2.0));
  const RunInput stays = event_of(R"({"frame": 0, "mouse": {"buttons": ["middle"]}})");
  CHECK_FALSE(stays.mouse->at);
  CHECK(event_of(R"({"frame": 0, "mouse": {"x": 0.5, "y": 1, "normalized": true}})").mouse->at->normalized);
}

TEST_CASE("a run event reads gamepads by number, with their buttons and axes") {
  const RunInput event = event_of(
      R"({"frame": 1, "pads": [{"buttons": ["a"]}, {"pad": 2, "axes": {"left_x": -1, "right_trigger": 0.5}}]})");
  REQUIRE(event.pads.size() == 2);
  CHECK(event.pads[0].pad == 0);
  CHECK(event.pads[0].buttons == std::vector<GamepadButton>{GamepadButton::A});
  CHECK(event.pads[1].pad == 2);
  REQUIRE(event.pads[1].axes.size() == 2);
  CHECK(event.pads[1].axes[0].axis == GamepadAxis::LeftX);
  CHECK(event.pads[1].axes[0].value == doctest::Approx(-1.0));
}

TEST_CASE("a run event reads a finger held on the screen, or a tap") {
  const RunInput touch = event_of(R"({"frame": 0, "touch": {"x": 10, "y": 20}})");
  REQUIRE(touch.touch);
  CHECK_FALSE(touch.touch->tap);
  CHECK(touch.touch->at.x == doctest::Approx(10.0));
  const RunInput tap = event_of(R"({"frame": 0, "tap": {"x": 0.25, "y": 0.75, "normalized": true}})");
  REQUIRE(tap.touch);
  CHECK(tap.touch->tap);
  CHECK(tap.touch->at.normalized);
}

TEST_CASE("a run event that is not one says why") {
  for (const char* text : {
           R"({"frame": 0})",
           R"({"keys": []})",
           R"([])",
           R"({"frame": 10, "keys": []})",
           R"({"frame": 0.5, "keys": []})",
           R"({"frame": 0, "keys": ["missing"]})",
           R"({"frame": 0, "keys": "w"})",
           R"({"frame": 0, "keys": [], "typo": 1})",
           R"({"frame": 0, "mouse": []})",
           R"({"frame": 0, "mouse": {"x": 1}})",
           R"({"frame": 0, "mouse": {"x": -1, "y": 0}})",
           R"({"frame": 0, "mouse": {"x": 2, "y": 0, "normalized": true}})",
           R"({"frame": 0, "mouse": {"x": 1, "y": 1, "normalized": "yes"}})",
           R"({"frame": 0, "mouse": {"buttons": ["thumb"]}})",
           R"({"frame": 0, "mouse": {"click": [1]}})",
           R"({"frame": 0, "mouse": {"wheel": "up"}})",
           R"({"frame": 0, "mouse": {"wheel": 1000}})",
           R"({"frame": 0, "mouse": {"scroll": 1}})",
           R"({"frame": 0, "pads": {}})",
           R"({"frame": 0, "pads": [{"pad": 4}]})",
           R"({"frame": 0, "pads": [{"pad": 1.5}]})",
           R"({"frame": 0, "pads": [{"pad": 1}, {"pad": 1}]})",
           R"({"frame": 0, "pads": [{"buttons": ["z"]}]})",
           R"({"frame": 0, "pads": [{"axes": {"left_z": 0}}]})",
           R"({"frame": 0, "pads": [{"axes": {"left_x": 2}}]})",
           R"({"frame": 0, "pads": [{"axes": {"left_trigger": -0.5}}]})",
           R"({"frame": 0, "pads": [{"axes": []}]})",
           R"({"frame": 0, "pads": [{"stick": 1}]})",
           R"({"frame": 0, "pads": [{}, {"pad": 1}, {"pad": 2}, {"pad": 3}, {"pad": 3}]})",
           R"({"frame": 0, "touch": {"x": 1}})",
           R"({"frame": 0, "touch": {"x": 1, "y": 1, "id": 0}})",
           R"({"frame": 0, "tap": 3})",
           R"({"frame": 0, "touch": {"x": 1, "y": 1}, "tap": {"x": 1, "y": 1}})",
           R"({"frame": 0, "mouse": {}, "touch": {"x": 1, "y": 1}})",
           R"({"frame": 0, "touches": {}})",
           R"({"frame": 0, "touches": [3]})",
           R"({"frame": 0, "touches": [{"x": 1}]})",
           R"({"frame": 0, "touches": [{"id": -1, "x": 1, "y": 1}]})",
           R"({"frame": 0, "touches": [{"id": 1.5, "x": 1, "y": 1}]})",
           R"({"frame": 0, "touches": [{"x": 1, "y": 1, "tap": "yes"}]})",
           R"({"frame": 0, "touches": [{"x": 1, "y": 1, "pressure": 1}]})",
           R"({"frame": 0, "touches": [{"id": 2, "x": 1, "y": 1}, {"id": 2, "x": 2, "y": 2}]})",
           R"({"frame": 0, "touches": [{"id": 1, "x": 1, "y": 1}, {"x": 2, "y": 2}]})",
           R"({"frame": 0, "mouse": {}, "touches": [{"x": 1, "y": 1}]})",
           R"({"frame": 0, "touch": {"x": 1, "y": 1}, "touches": [{"x": 1, "y": 1}]})",
       }) {
    CAPTURE(text);
    CHECK_FALSE(problem_of(text).empty());
  }
}

TEST_CASE("an event holds what it says on the input the game reads, in place of what was held") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  source.set_key(Key::A, true);
  const RunInput event = event_of(
      R"({"frame": 0, "keys": ["w"], "mouse": {"x": 0.5, "y": 0.25, "normalized": true, "buttons": ["left"]},
          "pads": [{"pad": 1, "buttons": ["b"], "axes": {"left_y": -1}}]})");
  apply_run_input(source, event, kScreen, plugged);
  CHECK_FALSE(source.is_key_down(Key::A));
  CHECK(source.is_key_down(Key::W));
  CHECK(source.mouse().x == doctest::Approx(320.0));
  CHECK(source.mouse().y == doctest::Approx(90.0));
  CHECK(held(source, MouseButton::Left));
  CHECK_FALSE(source.gamepad(0).connected);
  CHECK(source.gamepad(1).connected);
  CHECK(pad_held(source, 1, GamepadButton::B));
  CHECK(pad_axis(source, 1, GamepadAxis::LeftY) == doctest::Approx(-1.0));
  end_run_pulses(source, event, kScreen);
  CHECK(held(source, MouseButton::Left));
  apply_run_input(source, event_of(R"({"frame": 1, "keys": []})"), kScreen, plugged);
  CHECK_FALSE(held(source, MouseButton::Left));
  CHECK_FALSE(pad_held(source, 1, GamepadButton::B));
  CHECK(pad_axis(source, 1, GamepadAxis::LeftY) == doctest::Approx(0.0));
  CHECK(source.mouse().x == doctest::Approx(320.0));
}

TEST_CASE("a gamepad listed once stays plugged in, with nothing pressed until an event says so") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  apply_run_input(source, event_of(R"({"frame": 0, "pads": [{"pad": 3}]})"), kScreen, plugged);
  CHECK(source.gamepad(3).connected);
  apply_run_input(source, event_of(R"({"frame": 5, "keys": ["w"]})"), kScreen, plugged);
  CHECK(source.gamepad(3).connected);
  CHECK_FALSE(source.gamepad(2).connected);
}

TEST_CASE("a normalized point of 1 is the screen's last pixel") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  apply_run_input(source, event_of(R"({"frame": 0, "tap": {"x": 1, "y": 1, "normalized": true}})"), kScreen, plugged);
  CHECK(source.mouse().x == doctest::Approx(639.0));
  CHECK(source.mouse().y == doctest::Approx(359.0));
}

TEST_CASE("only a click or a tap lasts one frame") {
  CHECK(lasts_one_frame(event_of(R"({"frame": 0, "mouse": {"click": ["left"]}})")));
  CHECK(lasts_one_frame(event_of(R"({"frame": 0, "tap": {"x": 1, "y": 1}})")));
  CHECK_FALSE(lasts_one_frame(event_of(R"({"frame": 0, "mouse": {"buttons": ["left"], "wheel": 1}})")));
  CHECK_FALSE(lasts_one_frame(event_of(R"({"frame": 0, "touch": {"x": 1, "y": 1}})")));
}

TEST_CASE("clicks, the wheel and taps last their frame; a held button and a held finger do not end") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  const RunInput click =
      event_of(R"({"frame": 0, "mouse": {"buttons": ["left"], "click": ["left", "right"], "wheel": 3}})");
  apply_run_input(source, click, kScreen, plugged);
  CHECK(held(source, MouseButton::Right));
  CHECK(source.mouse().wheel == doctest::Approx(3.0));
  end_run_pulses(source, click, kScreen);
  CHECK(held(source, MouseButton::Left));
  CHECK_FALSE(held(source, MouseButton::Right));
  CHECK(source.mouse().wheel == doctest::Approx(0.0));

  const RunInput tap = event_of(R"({"frame": 1, "tap": {"x": 5, "y": 6}})");
  apply_run_input(source, tap, kScreen, plugged);
  CHECK(source.touch_pointer());
  CHECK(held(source, MouseButton::Left));
  CHECK(source.mouse().x == doctest::Approx(5.0));
  end_run_pulses(source, tap, kScreen);
  CHECK_FALSE(held(source, MouseButton::Left));

  const RunInput touch = event_of(R"({"frame": 2, "touch": {"x": 7, "y": 8}})");
  apply_run_input(source, touch, kScreen, plugged);
  end_run_pulses(source, touch, kScreen);
  CHECK(held(source, MouseButton::Left));
  CHECK(source.touch_pointer());
  apply_run_input(source, event_of(R"({"frame": 3, "keys": []})"), kScreen, plugged);
  CHECK_FALSE(source.touch_pointer());
  CHECK_FALSE(held(source, MouseButton::Left));
}

TEST_CASE("a click or a tap of a button the event before still holds would show no press") {
  const RunInput holds_left = event_of(R"({"frame": 0, "mouse": {"buttons": ["left"]}})");
  const RunInput finger = event_of(R"({"frame": 0, "touch": {"x": 1, "y": 1}})");
  const RunInput tap = event_of(R"({"frame": 5, "tap": {"x": 1, "y": 1}})");
  const RunInput left_click = event_of(R"({"frame": 5, "mouse": {"click": ["left"]}})");
  const RunInput right_click = event_of(R"({"frame": 5, "mouse": {"click": ["right"]}})");
  CHECK(hides_press(holds_left, tap));
  CHECK(hides_press(holds_left, left_click));
  CHECK(hides_press(finger, tap));
  CHECK(hides_press(finger, left_click));
  CHECK_FALSE(hides_press(holds_left, right_click));
  CHECK_FALSE(hides_press(tap, left_click));
  CHECK_FALSE(hides_press(event_of(R"({"frame": 0, "keys": []})"), tap));
}

TEST_CASE("a run event reads every finger on the screen, by id, held or tapping") {
  const RunInput event = event_of(R"({"frame": 0, "touches": [{"id": 7, "x": 10, "y": 20},
                                      {"x": 0.5, "y": 0.25, "normalized": true, "tap": true}]})");
  REQUIRE(event.touches);
  REQUIRE(event.touches->size() == 2);
  CHECK(event.touches->at(0).id == 7);
  CHECK_FALSE(event.touches->at(0).tap);
  CHECK(event.touches->at(1).id == 1);  // no id of its own: the second listed
  CHECK(event.touches->at(1).tap);
  CHECK(event.touches->at(1).at.normalized);
  const RunInput lifted = event_of(R"({"frame": 1, "touches": []})");
  REQUIRE(lifted.touches);
  CHECK(lifted.touches->empty());
}

// The screen is 640 by 360: the on-screen A button sits at about (582, 288), and a thumb landing
// at (100, 180) pushes the stick fully right by moving to (162, 180).
TEST_CASE("fingers at once work the on-screen controls, the first of them the pointer") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  const RunInput both =
      event_of(R"({"frame": 0, "touches": [{"id": 1, "x": 100, "y": 180}, {"id": 2, "x": 582, "y": 288}]})");
  apply_run_input(source, both, kScreen, plugged);
  CHECK(source.touch_pointer());
  CHECK(source.mouse().x == doctest::Approx(100.0));
  CHECK(source.mouse().y == doctest::Approx(180.0));
  CHECK(held(source, MouseButton::Left));
  CHECK(source.gamepad(0).connected);
  CHECK(pad_held(source, 0, GamepadButton::A));
  CHECK(pad_axis(source, 0, GamepadAxis::LeftX) == doctest::Approx(0.0));
  REQUIRE(source.touch_layout() != nullptr);
  CHECK(source.touch_layout()->a.pressed);

  // The same thumb, moved: the stick is pushed from where it landed, and A is let go.
  apply_run_input(source, event_of(R"({"frame": 3, "touches": [{"id": 1, "x": 162, "y": 180}]})"), kScreen, plugged);
  CHECK(pad_axis(source, 0, GamepadAxis::LeftX) == doctest::Approx(1.0));
  CHECK_FALSE(pad_held(source, 0, GamepadButton::A));
  CHECK(source.mouse().x == doctest::Approx(162.0));

  // Every finger up: the screen is still there, its controls standing in for the gamepad.
  apply_run_input(source, event_of(R"({"frame": 6, "touches": []})"), kScreen, plugged);
  CHECK(source.touch_pointer());
  CHECK_FALSE(held(source, MouseButton::Left));
  CHECK(source.gamepad(0).connected);
  CHECK(pad_axis(source, 0, GamepadAxis::LeftX) == doctest::Approx(0.0));

  // An event with no touches is no touch screen at all, as before.
  apply_run_input(source, event_of(R"({"frame": 9, "keys": []})"), kScreen, plugged);
  CHECK_FALSE(source.touch_pointer());
  CHECK_FALSE(source.gamepad(0).connected);
  CHECK(source.touch_layout() == nullptr);
}

TEST_CASE("the player's interface scale sizes the played touch screen's controls") {
  constexpr float kTwice = 2.0f;
  ScriptedInputSource source;
  source.set_touches({}, kScreen.width, kScreen.height);
  source.gamepad(0);
  REQUIRE(source.touch_layout() != nullptr);
  const float plain_radius = source.touch_layout()->a.radius;
  source.scale_touch_controls(kTwice);
  source.gamepad(0);
  REQUIRE(source.touch_layout() != nullptr);
  CHECK(source.touch_layout()->a.radius == doctest::Approx(plain_radius * kTwice));
}

TEST_CASE("a tapping finger lifts after its frame; the held ones stay down") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  const RunInput tap_a = event_of(
      R"({"frame": 0, "touches": [{"id": 1, "x": 100, "y": 180}, {"id": 2, "x": 582, "y": 288, "tap": true}]})");
  apply_run_input(source, tap_a, kScreen, plugged);
  CHECK(pad_held(source, 0, GamepadButton::A));
  end_run_pulses(source, tap_a, kScreen);
  CHECK_FALSE(pad_held(source, 0, GamepadButton::A));
  CHECK(held(source, MouseButton::Left));
  CHECK(source.mouse().x == doctest::Approx(100.0));

  // The first finger taps and the second holds: the pointer moves under the second.
  const RunInput tap_first =
      event_of(R"({"frame": 5, "touches": [{"id": 3, "x": 10, "y": 10, "tap": true}, {"id": 1, "x": 100, "y": 180}]})");
  apply_run_input(source, tap_first, kScreen, plugged);
  CHECK(source.mouse().x == doctest::Approx(10.0));
  end_run_pulses(source, tap_first, kScreen);
  CHECK(held(source, MouseButton::Left));
  CHECK(source.mouse().x == doctest::Approx(100.0));

  // Every finger tapping: the pointer is let go of too.
  const RunInput tap_all = event_of(R"({"frame": 9, "touches": [{"x": 10, "y": 10, "tap": true}]})");
  apply_run_input(source, tap_all, kScreen, plugged);
  end_run_pulses(source, tap_all, kScreen);
  CHECK_FALSE(held(source, MouseButton::Left));
  CHECK(source.gamepad(0).connected);
}

TEST_CASE("a plugged-in gamepad is read instead of the on-screen controls, and hidden controls stand in for none") {
  ScriptedInputSource source;
  PluggedPads plugged{};
  apply_run_input(source, event_of(R"({"frame": 0, "pads": [{"buttons": ["b"]}],
                               "touches": [{"x": 582, "y": 288}]})"),
                  kScreen, plugged);
  CHECK(pad_held(source, 0, GamepadButton::B));
  CHECK_FALSE(pad_held(source, 0, GamepadButton::A));
  CHECK(source.touch_layout() == nullptr);
  // The gamepad stays plugged in, so the controls stay out of its way.
  apply_run_input(source, event_of(R"({"frame": 5, "touches": [{"x": 582, "y": 288}]})"), kScreen, plugged);
  CHECK_FALSE(pad_held(source, 0, GamepadButton::A));
  CHECK(source.touch_layout() == nullptr);

  ScriptedInputSource hidden;
  PluggedPads none_plugged{};
  hidden.show_touch_controls(false);
  apply_run_input(hidden, event_of(R"({"frame": 0, "touches": [{"x": 582, "y": 288}]})"), kScreen, none_plugged);
  CHECK_FALSE(hidden.gamepad(0).connected);
  CHECK(hidden.touch_layout() == nullptr);
  CHECK(hidden.touch_pointer());
  CHECK(held(hidden, MouseButton::Left));
}

TEST_CASE("a tap among fingers lasts one frame, and a held finger hides a pointer tap after it") {
  const RunInput held_fingers = event_of(R"({"frame": 0, "touches": [{"x": 1, "y": 1}, {"x": 2, "y": 2}]})");
  const RunInput second_taps =
      event_of(R"({"frame": 5, "touches": [{"x": 1, "y": 1}, {"x": 2, "y": 2, "tap": true}]})");
  const RunInput first_taps = event_of(R"({"frame": 5, "touches": [{"x": 1, "y": 1, "tap": true}, {"x": 2, "y": 2}]})");
  CHECK(lasts_one_frame(second_taps));
  CHECK_FALSE(lasts_one_frame(held_fingers));
  CHECK(hides_press(held_fingers, first_taps));
  CHECK_FALSE(hides_press(held_fingers, second_taps));
  CHECK(hides_press(first_taps, first_taps));  // its second finger still holds the pointer down
}
