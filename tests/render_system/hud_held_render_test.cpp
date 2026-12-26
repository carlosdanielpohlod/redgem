// A frame's picture kept by the HUD (a dissolve's or a wipe's: Camera.cut_to) and drawn over the
// frames after, as see-through as asked and as wiped as asked, the right way up.
#include <doctest/doctest.h>

#include <vector>

#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kPictureSide = 256;  // the stage's picture, across and down
constexpr float kTop = 0.25f;      // a share of the picture down its top half
constexpr float kBottom = 0.75f;   // and its bottom half
constexpr float kLeft = 0.25f;     // a share of the picture across its left half
constexpr float kRight = 0.75f;    // and its right half
constexpr float kMiddle = 0.5f;
constexpr unsigned char kBright = 150;
constexpr unsigned char kDark = 70;
constexpr unsigned char kSome = 80;  // a channel half of a mix shows at least this much
constexpr float kOpaque = 1.0f;
constexpr float kHalfSeen = 0.5f;
constexpr long long kKeptFrame = 7;   // the frame a picture is kept in
constexpr long long kOtherFrame = 9;  // a frame whose hold was never painted

bool red(::Color c) { return c.r > kBright && c.g < kDark && c.b < kDark; }
bool blue(::Color c) { return c.b > kBright && c.r < kDark && c.g < kDark; }
bool mixed(::Color c) { return c.r > kSome && c.b > kSome && c.g < kDark; }

const redgem::Color kRed{1.0f, 0.0f, 0.0f, 1.0f};
const redgem::Color kBlue{0.0f, 0.0f, 1.0f, 1.0f};

HudItem rect(int y, int height, redgem::Color color) {
  HudItem item;
  item.kind = HudItem::Kind::Rect;
  item.y = y;
  item.width = kPictureSide;
  item.height = height;
  item.color = color;
  return item;
}

HudItem kind(HudItem::Kind what, float alpha = kOpaque, long long frame = 0, float wiped = 0.0f) {
  HudItem item;
  item.kind = what;
  item.kept_frame = frame;
  item.wiped = wiped;
  item.width = kPictureSide;
  item.height = kPictureSide;
  item.color = {1.0f, 1.0f, 1.0f, alpha};
  return item;
}

// A frame drawn all blue (the new camera's world), with the kept picture over it as seen as asked.
Picture blue_under_held(RenderStage& stage, float alpha, const char* name) {
  return stage.draw_hud({rect(0, kPictureSide, kBlue), kind(HudItem::Kind::Held, alpha)}, name);
}

}  // namespace

TEST_CASE("the HUD keeps a frame's picture and draws it over the frames after, fading as asked") {
  RenderStage stage;
  const Picture kept = stage.draw_hud({rect(0, kPictureSide, kRed), kind(HudItem::Kind::Hold)}, "held_kept");
  CHECK(red(kept.at(kMiddle, kMiddle)));
  CHECK(red(blue_under_held(stage, kOpaque, "held_whole").at(kMiddle, kMiddle)));
  CHECK(mixed(blue_under_held(stage, kHalfSeen, "held_half").at(kMiddle, kMiddle)));
  CHECK(blue(blue_under_held(stage, 0.0f, "held_gone").at(kMiddle, kMiddle)));
}

TEST_CASE("a kept picture is drawn the right way up") {
  RenderStage stage;
  stage.draw_hud(
      {rect(0, kPictureSide / 2, kRed), rect(kPictureSide / 2, kPictureSide / 2, kBlue), kind(HudItem::Kind::Hold)},
      "held_halves_kept");
  const Picture shown = stage.draw_hud({kind(HudItem::Kind::Held)}, "held_halves_shown");
  CHECK(red(shown.at(kMiddle, kTop)));
  CHECK(blue(shown.at(kMiddle, kBottom)));
}

TEST_CASE("a kept picture wiped halfway shows the new picture on the left, itself on the right") {
  RenderStage stage;
  // The kept picture is red on its left half, blue on its right; the new picture under it is blue
  // on the left and red on the right, so each side says which picture shows there.
  HudItem left_red = rect(0, kPictureSide, kRed);
  left_red.width = kPictureSide / 2;
  HudItem right_blue = rect(0, kPictureSide, kBlue);
  right_blue.x = kPictureSide / 2;
  right_blue.width = kPictureSide / 2;
  stage.draw_hud({left_red, right_blue, kind(HudItem::Kind::Hold)}, "held_wiped_kept");
  HudItem left_blue = rect(0, kPictureSide, kBlue);
  left_blue.width = kPictureSide / 2;
  HudItem right_red = rect(0, kPictureSide, kRed);
  right_red.x = kPictureSide / 2;
  right_red.width = kPictureSide / 2;
  const Picture shown =
      stage.draw_hud({left_blue, right_red, kind(HudItem::Kind::Held, kOpaque, 0, kMiddle)}, "held_wiped_half");
  CHECK(blue(shown.at(kLeft, kMiddle)));   // the edge has passed: the new picture
  CHECK(blue(shown.at(kRight, kMiddle)));  // not yet: the kept picture's own right half, unmoved
  const Picture gone =
      stage.draw_hud({left_blue, right_red, kind(HudItem::Kind::Held, kOpaque, 0, kOpaque)}, "held_wiped_all");
  CHECK(blue(gone.at(kLeft, kMiddle)));
  CHECK(red(gone.at(kRight, kMiddle)));  // wiped whole: only the new picture
}

TEST_CASE("before anything is kept, a kept picture draws nothing") {
  RenderStage stage;
  CHECK(blue(blue_under_held(stage, kOpaque, "held_nothing").at(kMiddle, kMiddle)));
}

TEST_CASE("a kept picture is drawn only for the frame that kept it") {
  RenderStage stage;
  stage.draw_hud({rect(0, kPictureSide, kRed), kind(HudItem::Kind::Hold, kOpaque, kKeptFrame)}, "held_frame_kept");
  const auto under = [&](long long frame, const char* name) {
    return stage.draw_hud({rect(0, kPictureSide, kBlue), kind(HudItem::Kind::Held, kOpaque, frame)}, name);
  };
  CHECK(red(under(kKeptFrame, "held_frame_same").at(kMiddle, kMiddle)));
  CHECK(blue(under(kOtherFrame, "held_frame_other").at(kMiddle, kMiddle)));
}
