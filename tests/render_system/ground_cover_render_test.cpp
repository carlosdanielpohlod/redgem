// Ground cover cards (GroundCover.field): the vertex shader lays each card of a blade mesh with an
// atlas where its patch stands, showing one cell of the material's picture.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/blade_mesh.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kMaterial = 0;
constexpr float kGlow = 2.0f;
constexpr int kCards = 24;
constexpr int kSegments = 2;
constexpr float kRadius = 0.3f;
constexpr float kShortest = 0.15f;
constexpr float kLongest = 0.3f;
constexpr float kFlat = 1.5707f;  // radians from upright: lying on the ground
constexpr float kUpright = 0.0f;
constexpr int kRows = 3;          // a field of kRows by kRows patches
constexpr float kRowStep = 0.6f;  // meters
constexpr Vec3 kAbove{0.0f, 3.0f, 0.4f};
constexpr Vec3 kLow{0.0f, 0.3f, 3.0f};  // a camera low over the ground, looking across it
constexpr int kCellSide = 16;           // pixels of a cell of the test atlas
constexpr int kTwoCells = 2;
constexpr int kClearly = 64;                 // (well over the bloom's glow round a card)
constexpr float kStandingCoversMore = 2.0f;  // times as much of a low view as lying cards
constexpr float kLighterShare = 0.25f;       // of the cards a lighter level keeps
constexpr float kLighterWiden = 2.0f;        // and how much bigger they are: 1 / sqrt(kLighterShare)
constexpr float kCoverSlack = 0.6f;          // the least share of the full level's ground a lighter one covers

constexpr ::Color kRedCell{220, 20, 20, 255};
constexpr ::Color kBlueCell{20, 20, 220, 255};

bool reddish(::Color c) { return c.r > c.g + kClearly && c.r > c.b + kClearly; }
bool bluish(::Color c) { return c.b > c.r + kClearly && c.b > c.g + kClearly; }
bool covered(::Color c) { return reddish(c) || bluish(c); }

// An atlas of two cells side by side, the left one red and the right one blue, both solid.
ImageData two_cell_atlas() {
  constexpr const char* kPng = ".png";
  Image image = GenImageColor(kCellSide * kTwoCells, kCellSide, kRedCell);
  ImageDrawRectangle(&image, kCellSide, 0, kCellSide, kCellSide, kBlueCell);
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, kPng, &count);
  ImageData data{{bytes, bytes + count}, kPng};
  MemFree(bytes);
  UnloadImage(image);
  return data;
}

// A cut-out material that shines with its atlas's colors: seen the same whatever the light.
MaterialDesc glowing_atlas(int image) {
  MaterialDesc material = test::glowing_material({1.0f, 1.0f, 1.0f, 1.0f}, kGlow);
  material.base_color_image = image;
  material.emissive_image = image;
  material.alpha_mode = AlphaMode::Mask;
  material.double_sided = true;
  return material;
}

BladeLook cards_lying(float least_tilt, float tilt) {
  BladeLook look;
  look.blades = kCards;
  look.segments = kSegments;
  look.radius = kRadius;
  look.shortest = kShortest;
  look.longest = kLongest;
  look.tilt = tilt;
  look.curl = 0.0f;
  look.root_shade = 1.0f;
  look.cards = {kTwoCells, 1, 1.0f, least_tilt};
  return look;
}

// A field's patches: kRows by kRows, kRowStep apart, around the middle.
std::vector<Vec3> field_places() {
  std::vector<Vec3> places;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kRows; ++column)
      places.push_back(
          {(static_cast<float>(column) - 1.0f) * kRowStep, 0.0f, (static_cast<float>(row) - 1.0f) * kRowStep});
  }
  return places;
}

Picture draw_cover(RenderStage& stage, const BladeLook& look, const std::string& name, Vec3 camera = kAbove) {
  SceneDesc desc;
  desc.images = {two_cell_atlas()};
  desc.materials = {glowing_atlas(0)};
  desc.meshes = {blade_mesh("Cards", look, kMaterial)};
  desc.nodes = {test::camera_at(camera)};
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  for (const Vec3& place : field_places()) set.places.push_back(redgem::Transform{place, {}, Vec3::one()});
  scene.scattered().add(set);
  return stage.draw(scene, name);
}

}  // namespace

TEST_CASE("ground cover cards show the cells of their atlas, each card one picked at random") {
  RenderStage stage;
  const Picture cover = draw_cover(stage, cards_lying(kFlat, kFlat), "ground_cover_cells");
  CHECK(cover.find(reddish).count > 0);
  CHECK(cover.find(bluish).count > 0);
}

TEST_CASE("seen low across the ground, standing cards cover far more of the view than lying ones") {
  RenderStage stage;
  const Picture flat = draw_cover(stage, cards_lying(kFlat, kFlat), "ground_cover_flat", kLow);
  const Picture upright = draw_cover(stage, cards_lying(kUpright, kUpright), "ground_cover_upright", kLow);
  const auto lying = static_cast<float>(flat.find(covered).count);
  const auto standing = static_cast<float>(upright.find(covered).count);
  CHECK(lying > 0.0f);  // (lying cards still show, foreshortened)
  CHECK(standing > lying * kStandingCoversMore);
}

TEST_CASE("a lighter level's cards are fewer but bigger: they cover about as much ground") {
  RenderStage stage;
  const Picture full = draw_cover(stage, cards_lying(kFlat, kFlat), "ground_cover_full");
  BladeLook lighter = cards_lying(kFlat, kFlat);
  lighter.blades = static_cast<int>(kCards * kLighterShare);
  lighter.widen = kLighterWiden;
  const Picture light = draw_cover(stage, lighter, "ground_cover_light");
  const auto whole = static_cast<float>(full.find(covered).count);
  REQUIRE(whole > 0.0f);
  CHECK(static_cast<float>(light.find(covered).count) > whole * kCoverSlack);
}
