#include <doctest/doctest.h>

#include <cmath>

#include "input/touch_controls.hpp"

using namespace redgem;

namespace {

constexpr float kWidth = 1600.0f;
constexpr float kHeight = 720.0f;
constexpr int kThumb = 7;  // ids of the fingers
constexpr int kOtherFinger = 9;
constexpr float kLanding = 300.0f;  // where the left thumb lands, both ways
constexpr float kFarPush = 400.0f;  // pixels: much further than the stick reaches, yet a move a thumb makes
constexpr float kRightSide = 1200.0f;
constexpr int kWanderSteps = 10;  // frames a thumb takes to slide across the screen
constexpr float kTwice = 2.0f;    // the largest interface scale a player can ask for
constexpr float kHalf = 0.5f;     // and the smallest

float axis(const GamepadSample& pad, GamepadAxis which) { return pad.axes[static_cast<std::size_t>(which)]; }
bool button(const GamepadSample& pad, GamepadButton which) { return pad.buttons[static_cast<std::size_t>(which)]; }

}  // namespace

TEST_CASE("with no finger down the touch gamepad is there, at rest") {
  TouchControls controls;
  const GamepadSample pad = controls.update({}, kWidth, kHeight);
  CHECK(pad.connected);
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(0.0f));
  CHECK_FALSE(button(pad, GamepadButton::A));
  CHECK_FALSE(controls.layout().stick_base.pressed);
  CHECK(controls.layout().a.x > kWidth / 2.0f);           // the buttons are on the right
  CHECK(controls.layout().stick_base.x < kWidth / 2.0f);  // the stick rests on the left
}

TEST_CASE("the stick starts where the left thumb lands and follows it, up to a full push") {
  TouchControls controls;
  GamepadSample pad = controls.update({{kThumb, kLanding, kLanding}}, kWidth, kHeight);
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(0.0f));  // just landed
  CHECK(controls.layout().stick_base.x == doctest::Approx(kLanding));
  const float reach = controls.layout().stick_base.radius;

  pad = controls.update({{kThumb, kLanding + reach / 2.0f, kLanding}}, kWidth, kHeight);
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(0.5f));
  CHECK(axis(pad, GamepadAxis::LeftY) == doctest::Approx(0.0f));
  pad = controls.update({{kThumb, kLanding, kLanding - kFarPush}}, kWidth, kHeight);
  CHECK(axis(pad, GamepadAxis::LeftY) == doctest::Approx(-1.0f));  // up, and no more than all the way
  CHECK(controls.layout().stick_knob.y == doctest::Approx(kLanding - reach));
  // The thumb may wander anywhere once it is on the stick, even over the buttons.
  const TouchCircle a_button = controls.layout().a;
  for (int step = 1; step <= kWanderSteps; ++step) {
    const float along = static_cast<float>(step) / static_cast<float>(kWanderSteps);
    pad = controls.update(
        {{kThumb, kLanding + (a_button.x - kLanding) * along, kLanding + (a_button.y - kLanding) * along}}, kWidth,
        kHeight);
  }
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(1.0f).epsilon(0.05));
  CHECK_FALSE(button(pad, GamepadButton::A));

  pad = controls.update({}, kWidth, kHeight);  // let go
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(0.0f));
  CHECK_FALSE(controls.layout().stick_base.pressed);
}

TEST_CASE("buttons answer to fingers on them, while another holds the stick") {
  TouchControls controls;
  controls.update({}, kWidth, kHeight);
  const TouchLayout at = controls.layout();
  GamepadSample pad = controls.update({{kThumb, kLanding, kLanding}, {kOtherFinger, at.a.x, at.a.y}}, kWidth, kHeight);
  CHECK(button(pad, GamepadButton::A));
  CHECK_FALSE(button(pad, GamepadButton::B));
  CHECK(controls.layout().a.pressed);
  pad = controls.update({{kThumb, kLanding + kFarPush, kLanding}, {kOtherFinger, at.b.x, at.b.y}}, kWidth, kHeight);
  CHECK(button(pad, GamepadButton::B));
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(1.0f));
  pad = controls.update({{kOtherFinger, at.start.x, at.start.y}}, kWidth, kHeight);
  CHECK(button(pad, GamepadButton::Start));
  // A finger on the right that is on no button does nothing (it is not a second stick).
  pad = controls.update({{kOtherFinger, kRightSide, kLanding}}, kWidth, kHeight);
  CHECK_FALSE(button(pad, GamepadButton::A));
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(0.0f));
}

TEST_CASE("the controls keep their proportions on any screen") {
  TouchControls small, large;
  small.update({}, kWidth, kHeight);
  large.update({}, kWidth * 2.0f, kHeight * 2.0f);
  CHECK(large.layout().a.radius == doctest::Approx(small.layout().a.radius * 2.0f));
  CHECK(large.layout().a.x == doctest::Approx(small.layout().a.x * 2.0f));
}

TEST_CASE("the player's interface scale sizes the controls and their reach, as it does the interface") {
  TouchControls plain, bigger, smaller, explicit_one, unscaled;
  plain.update({}, kWidth, kHeight);
  bigger.update({}, kWidth, kHeight, kTwice);
  smaller.update({}, kWidth, kHeight, kHalf);
  explicit_one.update({}, kWidth, kHeight, 1.0f);
  unscaled.update({}, kWidth, kHeight, 0.0f);  // no scale at all is the game's own
  const TouchLayout at = plain.layout();
  const TouchLayout scaled = bigger.layout();

  // At 1 nothing moved, and neither did a scale that is none.
  CHECK(explicit_one.layout().a.x == doctest::Approx(at.a.x));
  CHECK(explicit_one.layout().a.radius == doctest::Approx(at.a.radius));
  CHECK(explicit_one.layout().stick_base.x == doctest::Approx(at.stick_base.x));
  CHECK(unscaled.layout().a.radius == doctest::Approx(at.a.radius));

  // Every circle is twice as big, and twice as far from the edge it sits by.
  CHECK(scaled.stick_base.radius == doctest::Approx(at.stick_base.radius * kTwice));
  CHECK(scaled.stick_knob.radius == doctest::Approx(at.stick_knob.radius * kTwice));
  CHECK(scaled.a.radius == doctest::Approx(at.a.radius * kTwice));
  CHECK(scaled.b.radius == doctest::Approx(at.b.radius * kTwice));
  CHECK(scaled.start.radius == doctest::Approx(at.start.radius * kTwice));
  CHECK(kWidth - scaled.a.x == doctest::Approx((kWidth - at.a.x) * kTwice));
  CHECK(kHeight - scaled.a.y == doctest::Approx((kHeight - at.a.y) * kTwice));
  CHECK(kWidth - scaled.b.x == doctest::Approx((kWidth - at.b.x) * kTwice));
  CHECK(scaled.start.y == doctest::Approx(at.start.y * kTwice));
  CHECK(scaled.stick_base.x == doctest::Approx(at.stick_base.x * kTwice));
  CHECK(kHeight - scaled.stick_base.y == doctest::Approx((kHeight - at.stick_base.y) * kTwice));
  // Half the scale is half the size, closer into the corner.
  CHECK(smaller.layout().a.radius == doctest::Approx(at.a.radius * kHalf));
  CHECK(kWidth - smaller.layout().a.x == doctest::Approx((kWidth - at.a.x) * kHalf));

  // What a finger answers to moves with what is drawn: the middle of the bigger A presses it,
  // and that same spot is off the plain button altogether.
  TouchControls pressed, missed;
  const GamepadSample on_scaled = pressed.update({{kOtherFinger, scaled.a.x, scaled.a.y}}, kWidth, kHeight, kTwice);
  CHECK(button(on_scaled, GamepadButton::A));
  CHECK(pressed.layout().a.pressed);
  const GamepadSample on_plain = missed.update({{kOtherFinger, scaled.a.x, scaled.a.y}}, kWidth, kHeight);
  CHECK_FALSE(button(on_plain, GamepadButton::A));

  // A thumb travels twice as far for a full push: the plain reach is half of one now, and the
  // knob stays under the thumb.
  TouchControls held;
  held.update({{kThumb, kLanding, kLanding}}, kWidth, kHeight, kTwice);
  const GamepadSample pad =
      held.update({{kThumb, kLanding + at.stick_base.radius, kLanding}}, kWidth, kHeight, kTwice);
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(kHalf));
  CHECK(held.layout().stick_knob.x == doctest::Approx(kLanding + at.stick_base.radius));
}

TEST_CASE("a finger that lands on a button with the lifted thumb's number is a button press, not the stick") {
  TouchControls controls;
  controls.update({{kThumb, kLanding, kLanding}}, kWidth, kHeight);
  const TouchLayout at = controls.layout();
  // The thumb is gone and, the same frame, a finger given its number is on A.
  const GamepadSample pad = controls.update({{kThumb, at.a.x, at.a.y}}, kWidth, kHeight);
  CHECK(button(pad, GamepadButton::A));
  CHECK(axis(pad, GamepadAxis::LeftX) == doctest::Approx(0.0f));
  CHECK_FALSE(controls.layout().stick_base.pressed);
}

TEST_CASE("a stick is pushed by how far the thumb is from where it landed, never past its reach") {
  constexpr float kReach = 100.0f;
  constexpr float kHalfWay = 50.0f;
  constexpr float kFar = 300.0f;
  const StickPush half = stick_push(kHalfWay, 0.0f, kReach);
  CHECK(half.x == doctest::Approx(kHalfWay / kReach));
  CHECK(half.y == doctest::Approx(0.0f));
  // Far off in a diagonal: a full push, still in that direction.
  const StickPush far = stick_push(-kFar, kFar, kReach);
  CHECK(std::hypot(far.x, far.y) == doctest::Approx(1.0f));
  CHECK(far.x == doctest::Approx(-far.y));
  CHECK(far.x < 0.0f);
  // A stick with no reach cannot be pushed.
  const StickPush none = stick_push(kHalfWay, kHalfWay, 0.0f);
  CHECK(none.x == 0.0f);
  CHECK(none.y == 0.0f);
}
