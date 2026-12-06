#include <doctest/doctest.h>

#include "editor/gated_input_source.hpp"

using namespace redgem;

namespace {

constexpr float kViewX = 120.0f;  // where the Scene view's image starts in the window
constexpr float kViewY = 48.0f;

}  // namespace

TEST_CASE("a game without the Scene view's focus gets no keys, buttons, wheel, gamepad or text") {
  GatedInputSource input;
  input.enabled = false;
  CHECK_FALSE(input.is_key_down(Key::Space));
  const MouseSample mouse = input.mouse();
  for (const bool held : mouse.buttons) CHECK_FALSE(held);
  CHECK(mouse.wheel == 0.0f);
  CHECK_FALSE(input.gamepad(kFirstGamepad).connected);
  CHECK(input.typed_text().empty());
}

TEST_CASE("the game sees the mouse in the Scene view's own pixels") {
  GatedInputSource in_window;
  GatedInputSource in_view;
  in_view.origin_x = kViewX;
  in_view.origin_y = kViewY;
  const MouseSample whole = in_window.mouse();
  const MouseSample shifted = in_view.mouse();
  CHECK(whole.x - shifted.x == doctest::Approx(kViewX));
  CHECK(whole.y - shifted.y == doctest::Approx(kViewY));
}

namespace {

constexpr std::size_t kLeft = 0;
constexpr int kSettleFrames = 3;  // frames the mouse is left out for after the focus or capture changes

MouseSample pointer_at(float x, float y, bool left_down = false) {
  MouseSample sample;
  sample.x = x;
  sample.y = y;
  sample.buttons[kLeft] = left_down;
  return sample;
}

}  // namespace

TEST_CASE("the mouse moves the game only once the Scene view has had the focus a few frames") {
  GatedInputSource input;
  input.follow(pointer_at(10.0f, 10.0f), false, false);
  CHECK(input.mouse_jumped());  // the editor has the mouse
  for (int frame = 0; frame < kSettleFrames; ++frame) {
    input.follow(pointer_at(20.0f, 30.0f), true, false);
    CHECK(input.mouse_jumped());  // the frames the view takes the focus
  }
  input.follow(pointer_at(25.0f, 30.0f), true, false);
  CHECK_FALSE(input.mouse_jumped());
}

TEST_CASE("the jump to the window's middle as the game captures the pointer moves nothing") {
  GatedInputSource input;
  for (int frame = 0; frame <= kSettleFrames; ++frame) input.follow(pointer_at(10.0f, 10.0f), true, false);
  CHECK_FALSE(input.mouse_jumped());
  for (int frame = 0; frame < kSettleFrames; ++frame) {
    input.follow(pointer_at(640.0f, 360.0f), true, true);
    CHECK(input.mouse_jumped());  // a platform may report the warp a frame or two late
  }
  input.follow(pointer_at(645.0f, 360.0f), true, true);
  CHECK_FALSE(input.mouse_jumped());
}

TEST_CASE("the click that gives the Scene view the focus is not the game's") {
  GatedInputSource input;
  input.follow(pointer_at(0.0f, 0.0f, true), false, false);
  input.follow(pointer_at(0.0f, 0.0f, true), true, false);
  CHECK_FALSE(input.seen(pointer_at(0.0f, 0.0f, true)).buttons[kLeft]);
  input.follow(pointer_at(0.0f, 0.0f, false), true, false);
  input.follow(pointer_at(0.0f, 0.0f, true), true, false);
  CHECK(input.seen(pointer_at(0.0f, 0.0f, true)).buttons[kLeft]);
}
