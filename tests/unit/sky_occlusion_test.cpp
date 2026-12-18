// How much of the sky each surface sees: the directions the scene is seen from over the sky, which
// view a frame draws again, and where each lies in the atlas.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "render/shaders/lit_sky_occlusion.hpp"
#include "render/sky_occlusion.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;
using redgem::test::kTolerance;

namespace {

constexpr Vec3 kEye{10.0f, 2.0f, -4.0f};
constexpr float kLowSkew = 0.15f;         // how far from overhead the views' mean may lean, at most
constexpr float kSomewhatHigher = 10.0f;  // meters straight up: up a house, still in the views

// A GLSL float constant's declaration, as the shaders write it (one decimal).
std::string float_constant(const char* name, float value) {
  char text[64];
  std::snprintf(text, sizeof text, "const float %s = %.1f;", name, static_cast<double>(value));
  return text;
}

std::string int_constant(const char* name, int value) {
  return "const int " + std::string(name) + " = " + std::to_string(value) + ";";
}

SkyViews all_drawn_round(Vec3 eye) {
  SkyViews views;
  for (int i = 0; i < kSkyViews; ++i) note_sky_view(views, i, eye);
  return views;
}

}  // namespace

TEST_CASE("the sky's views are unit directions spread from overhead down to the lowest") {
  Vec3 mean = Vec3::zero();
  for (int i = 0; i < kSkyViews; ++i) {
    const Vec3 direction = sky_view_direction(i);
    CHECK(length(direction) == doctest::Approx(1.0f).epsilon(kTolerance));
    CHECK(direction.y >= kLowestSkyView);
    mean = mean + direction / static_cast<float>(kSkyViews);
  }
  CHECK(sky_view_direction(0).y > sky_view_direction(kSkyViews - 1).y);
  CHECK(std::hypot(mean.x, mean.z) < kLowSkew);  // no side of the sky looked from more than another
}

TEST_CASE("a frame draws the views never drawn first, in order") {
  SkyViews views;
  CHECK(sky_view_due(views, kEye) == 0);
  note_sky_view(views, 0, kEye);
  CHECK(sky_view_due(views, kEye) == 1);
}

TEST_CASE("a new scene draws no view until it settles, then one a frame until all are drawn") {
  SkyViews views;
  for (int i = 0; i + 1 < kSkySettleFrames; ++i) {
    CHECK_FALSE(sky_view_this_frame(views));
    note_sky_view(views, kNoSkyView, kEye);
  }
  for (int view = 0; view < kSkyViews; ++view) {
    CHECK(sky_view_this_frame(views));
    note_sky_view(views, view, kEye);
  }
  CHECK_FALSE(sky_view_this_frame(views));
}

TEST_CASE("once all are drawn, a view is drawn only every few frames") {
  SkyViews views = all_drawn_round(kEye);
  for (int i = 0; i + 1 < kSkyDrawGap; ++i) {
    CHECK_FALSE(sky_view_this_frame(views));
    note_sky_view(views, kNoSkyView, kEye);
  }
  CHECK(sky_view_this_frame(views));
}

TEST_CASE("views drawn round the eye are kept until the eye leaves them behind") {
  SkyViews views = all_drawn_round(kEye);
  CHECK(sky_view_due(views, kEye) == kNoSkyView);
  CHECK(sky_view_due(views, kEye + Vec3{0.0f, kSomewhatHigher, 0.0f}) == kNoSkyView);
  CHECK(sky_view_due(views, kEye + Vec3{0.0f, kSkyViewClimb * 1.5f, 0.0f}) != kNoSkyView);
  const Vec3 away = kEye + Vec3{kSkyViewMove * 1.5f, 0.0f, 0.0f};
  note_sky_view(views, 3, away);  // (one already drawn round the new place)
  const int due = sky_view_due(views, away);
  CHECK(due != kNoSkyView);
  CHECK(due != 3);
}

TEST_CASE("the views are drawn again one after another every so many frames") {
  SkyViews views = all_drawn_round(kEye);
  views.next_refresh = 0;
  for (int i = 0; i + 1 < kSkyRefreshFrames; ++i) {
    CHECK(sky_view_due(views, kEye) == kNoSkyView);
    note_sky_view(views, kNoSkyView, kEye);
  }
  CHECK(sky_view_due(views, kEye) == 0);
  note_sky_view(views, 0, kEye);
  CHECK(views.next_refresh == 1);
}

TEST_CASE("views asked to be drawn again are, one after another, still read until then") {
  SkyViews views = all_drawn_round(kEye);
  redraw_sky_views(views);
  CHECK(views.drawn.back());
  const int first = sky_view_due(views, kEye);
  CHECK(first != kNoSkyView);
  note_sky_view(views, first, kEye);
  const int second = sky_view_due(views, kEye);
  CHECK(second != kNoSkyView);
  CHECK(second != first);
}

TEST_CASE("the shaders' sky view constants are the engine's") {
  const std::string common = shaders::kSkyOcclusionCommon;
  const std::string lit = shaders::kLitSkyOcclusion;
  CHECK(common.find(int_constant("SKY_VIEWS", kSkyViews)) != std::string::npos);
  CHECK(common.find(float_constant("SKY_TILES_ACROSS", static_cast<float>(kSkyTilesAcross))) != std::string::npos);
  CHECK(common.find(int_constant("SKY_ROWS", kSkyRows)) != std::string::npos);
  CHECK(common.find(float_constant("SKY_EDGE_FADE", kSkyEdgeFade)) != std::string::npos);
  CHECK(lit.find(float_constant("SKY_SAY_NEAR", kSkySayNear)) != std::string::npos);
  CHECK(lit.find(float_constant("SKY_SAY_FAR", kSkySayFar)) != std::string::npos);
}

TEST_CASE("each view has a tile of its own in the atlas") {
  const float tile = 1.0f / static_cast<float>(kSkyTilesAcross);
  CHECK(sky_tile(0).x == doctest::Approx(0.0f));
  CHECK(sky_tile(1).x == doctest::Approx(tile));
  CHECK(sky_tile(kSkyTilesAcross).y == doctest::Approx(tile));
  const SkyTile last = sky_tile(kSkyViews - 1);
  CHECK(last.x + tile <= 1.0f + kTolerance);
  CHECK(last.y + tile <= 1.0f + kTolerance);
}
