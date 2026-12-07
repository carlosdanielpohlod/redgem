// System test: color pictures decode with the sRGB curve, and shrink in linear light, drawn in a
// real window and read back as pixels. A card glowing by a dark picture glows as much as one whose
// glow is that dark color's linear value; a fine black and white checker seen from afar glows as
// the grey of half the light, not darker.
#include <doctest/doctest.h>

#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/color_space.hpp"
#include "scene/scene_config.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr float kMiddle = 0.5f;
constexpr Vec3 kCamera{0.0f, 0.0f, 10.0f};
constexpr Vec3 kCardTurn{90.0f, 0.0f, 0.0f};  // degrees: the plane, turned to face the camera
// The plane is 10 m across: the card is 4 m, about 120 pixels of the picture from the camera.
constexpr Vec3 kCardSize{0.4f, 1.0f, 0.4f};
constexpr float kGlow = 4.0f;
// The checker repeats this often across the card: about eight texels to a pixel, so every pixel
// reads its smallest copy, the 1 by 1 one. (Seen any closer, the full-size checker's texels are
// blended as sRGB values by the card and the test would not be about the smaller copies.)
constexpr float kTiles = 512.0f;
constexpr int kCheckerSide = 2;
constexpr unsigned char kDarkLevel = 20;           // an sRGB level whose 2.2 power is far under its curve's
constexpr unsigned char kHalfLightLevel = 188;     // sRGB of half the light
constexpr unsigned char kPlainAverageLevel = 128;  // black and white averaged as sRGB values: darker
constexpr float kCheckerGlow = 1.0f;               // half of it stays well under white, so darker shows
constexpr int kAlike = 6;                          // of 765: as bright, but for rounding
constexpr int kNoticeably = 20;                    // of 765
constexpr double kStill = 0.0;
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr unsigned char kOpaque = 255;
constexpr ::Color kWhitePixel{255, 255, 255, kOpaque};
constexpr ::Color kBlackPixel{0, 0, 0, kOpaque};

int luma(::Color c) { return c.r + c.g + c.b; }

NodeDesc environment_of(PropertyMap props) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(props);
  node.props["environment"] = true;
  return node;
}

ImageData png_of(Image image) {
  constexpr const char* kPng = ".png";
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, kPng, &count);
  ImageData data{{bytes, bytes + count}, kPng};
  MemFree(bytes);
  UnloadImage(image);
  return data;
}

// A card facing the camera glowing white `glow` times over, times `picture` (none: kNoIndex) tiled
// `tiles` times across it, in the dark.
SceneDesc glowing_card(const std::vector<ImageData>& images, int picture, Vec3 glow, float tiles) {
  SceneDesc desc;
  desc.images = images;
  MaterialDesc material;
  material.base_color = kBlack;
  material.emissive = glow;
  material.emissive_image = picture;
  desc.materials = {material};
  MeshDesc card{"Card", {make_primitive(PrimitiveShape::Plane)}, {}};
  PrimitiveDesc& part = card.primitives[0];
  part.material = 0;
  for (float& uv : part.texcoords) uv *= tiles;
  for (std::size_t i = 0; i < part.positions.size(); i += config::kFloatsPerPosition)
    card.bounds.include(vec3_from(&part.positions[i]));
  desc.meshes = {card};
  NodeDesc node;
  node.name = "Card";
  node.mesh = 0;
  node.local.rotation = quat_from_euler_degrees(kCardTurn);
  node.local.scale = kCardSize;
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = 0.0f;
  const PropertyMap look = {{"ambient", kStill},  {"fog_density", kStill},  {"bloom", kStill},
                            {"sun_glow", kStill}, {"auto_exposure", false}, {"vignette", kStill}};
  desc.nodes = {test::camera_at(kCamera), node, sun, environment_of(look)};
  return desc;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

}  // namespace

TEST_CASE("a dark color picture glows as much as its sRGB level's linear light") {
  RenderStage stage;
  const ::Color level{kDarkLevel, kDarkLevel, kDarkLevel, kOpaque};
  const std::vector<ImageData> dark = {png_of(GenImageColor(1, 1, level))};
  const ::Color pictured = middle_of(stage, glowing_card(dark, 0, Vec3::one() * kGlow, 1.0f), "srgb_dark_picture");
  const float linear = linear_from_srgb(static_cast<float>(kDarkLevel) / kMaxColorChannel);
  const ::Color said =
      middle_of(stage, glowing_card({}, kNoIndex, Vec3::one() * (kGlow * linear), 1.0f), "srgb_dark_factor");
  CHECK(luma(pictured) > kNoticeably);  // (dark, but not black: the test means something)
  CHECK(std::abs(luma(pictured) - luma(said)) <= kAlike);
}

TEST_CASE("a fine black and white checker seen shrunk glows as half the light, not darker") {
  RenderStage stage;
  const std::vector<ImageData> checker = {
      png_of(GenImageChecked(kCheckerSide, kCheckerSide, 1, 1, kWhitePixel, kBlackPixel))};
  const ::Color level{kHalfLightLevel, kHalfLightLevel, kHalfLightLevel, kOpaque};
  const std::vector<ImageData> grey = {png_of(GenImageColor(1, 1, level))};
  const ::Color plain{kPlainAverageLevel, kPlainAverageLevel, kPlainAverageLevel, kOpaque};
  const std::vector<ImageData> darker = {png_of(GenImageColor(1, 1, plain))};
  const Vec3 glow = Vec3::one() * kCheckerGlow;
  const ::Color shrunk = middle_of(stage, glowing_card(checker, 0, glow, kTiles), "srgb_checker_shrunk");
  const ::Color even = middle_of(stage, glowing_card(grey, 0, glow, kTiles), "srgb_half_grey");
  const ::Color averaged_shown = middle_of(stage, glowing_card(darker, 0, glow, kTiles), "srgb_plain_average");
  CHECK(luma(even) - luma(averaged_shown) > kNoticeably);  // (the test tells the two apart)
  // Copies averaged as sRGB values (the card's own) would show the darker plain average here.
  CHECK(std::abs(luma(shrunk) - luma(even)) <= kAlike);
}
