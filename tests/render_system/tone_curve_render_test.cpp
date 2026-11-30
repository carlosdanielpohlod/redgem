// System test: the tone curves, drawn in a real window. Middle grey comes out as light through
// each; a bright yellow-green comes out pale toward white through the filmic curve and AgX, as
// foliage in full sun does, not lime as through the standard one; a bright red keeps its hue
// through the filmic curve, where the standard one turns it pink.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>

#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 2.0f};                   // the cube fills the middle of the picture
constexpr float kMiddleGrey = 0.18f;                          // linear light
constexpr redgem::Color kBrightLeaf{0.6f, 1.4f, 0.1f, 1.0f};  // a sunlit leaf's yellow-green, in linear light
constexpr redgem::Color kBrightRed{2.0f, 0.2f, 0.2f, 1.0f};
constexpr int kRedOverOthers = 120;  // of 255: the standard curve leaves it at 98 (pink)
constexpr float kMiddle = 0.5f;      // across and down the picture
// Middle grey through either curve: as light as RedGem's earlier curve showed it (0.267 linear, 140
// of 255 shown), give or take this much.
constexpr int kMiddleGreyShown = 140;
constexpr int kGreyTolerance = 6;
// The leaf's blue, at least (of 255): the standard curve, channel by channel, shows it at 99, a
// lime; the filmic curve and AgX bring it up toward white.
constexpr int kPaleBlue = 130;

// A night with nothing in it but the glowing cube: no sky, fog, bloom, vignette or grade.
NodeDesc plain_night(const std::string& curve) {
  NodeDesc node;
  node.name = "Environment";
  node.props["environment"] = true;
  for (const char* color : {"sky_top", "sky_horizon", "ground_color", "fog_color"})
    node.props[color] = std::string("#000000");
  for (const char* off : {"fog_density", "ambient", "bloom", "vignette", "sun_glow", "grain", "ambient_occlusion"})
    node.props[off] = 0.0;
  node.props["tone_mapping"] = curve;
  return node;
}

// The middle of the picture of a cube that shines `color`, shown through `curve`.
::Color shown(RenderStage& stage, redgem::Color color, const std::string& curve, const std::string& name) {
  SceneDesc desc;
  MaterialDesc glowing;  // black, so that only its own light shows, whatever lights it
  glowing.base_color = redgem::Color{0.0f, 0.0f, 0.0f, 1.0f};
  glowing.emissive = Vec3{color.r, color.g, color.b};
  desc.materials = {glowing};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc cube;
  cube.name = "Cube";
  cube.mesh = 0;
  desc.nodes = {test::camera_at(kCameraAt), cube, plain_night(curve)};
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

int saturation(::Color c) { return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}); }

}  // namespace

TEST_CASE("middle grey comes out as light through every curve") {
  RenderStage stage;
  const redgem::Color grey{kMiddleGrey, kMiddleGrey, kMiddleGrey, 1.0f};
  for (const std::string curve : {"", "filmic", "agx"}) {
    const ::Color c = shown(stage, grey, curve, "tone_curve_grey_" + (curve.empty() ? std::string("standard") : curve));
    CHECK(std::abs(static_cast<int>(c.g) - kMiddleGreyShown) <= kGreyTolerance);
    CHECK(saturation(c) <= kGreyTolerance);
  }
}

TEST_CASE("a bright yellow-green comes out pale toward white through the filmic curve and AgX, not lime") {
  RenderStage stage;
  for (const std::string curve : {"filmic", "agx"}) {
    const ::Color c = shown(stage, kBrightLeaf, curve, "tone_curve_leaf_" + curve);
    CHECK(c.g > c.r);  // still a yellow-green
    CHECK(c.r > c.b);
    CHECK(static_cast<int>(c.b) >= kPaleBlue);
  }
}

TEST_CASE("a bright red keeps its hue through the filmic curve, where one channel by channel paled it") {
  RenderStage stage;
  const ::Color c = shown(stage, kBrightRed, "filmic", "tone_curve_red_filmic");
  CHECK(static_cast<int>(c.r) - std::max(c.g, c.b) >= kRedOverOthers);
}
