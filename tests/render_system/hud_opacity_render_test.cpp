// What a HUD draws half-seen over the picture blends with its colors and leaves the picture opaque:
// a menu's shade over the whole of it must not make a picture saved see-through.
#include <doctest/doctest.h>

#include <vector>

#include "render/picture_check.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kPictureSide = 256;  // the stage's picture, across and down
constexpr float kMiddle = 0.5f;
constexpr float kHalf = 0.5f;
constexpr int kHalfShade = 128;       // white under a half-seen black
constexpr double kShadeSlack = 0.02;  // what rounding may move it by, as a share of it

HudItem half_seen_shade() {
  HudItem item;
  item.kind = HudItem::Kind::Rect;
  item.width = kPictureSide;
  item.height = kPictureSide;
  item.color = {0.0f, 0.0f, 0.0f, kHalf};
  return item;
}

}  // namespace

TEST_CASE("a half-seen panel over the whole picture darkens it and leaves it opaque") {
  RenderStage stage;
  const Picture picture = stage.draw_hud({half_seen_shade()}, "hud_half_seen_panel");
  const ::Color shaded = picture.at(kMiddle, kMiddle);
  CHECK(static_cast<int>(shaded.r) == doctest::Approx(kHalfShade).epsilon(kShadeSlack));
  CHECK(shaded.a == kOpaque);
}
