// System test: a cut-out card of leaves keeps its coverage far away, where it is drawn from its
// smallest copies (see coverage_mips.hpp), drawn in a real window.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kLeavesSide = 256;  // texels of the leaves' picture
// Leaves as noise: mostly faint alpha, a fifth of it over the cutoff (alpha = u^3 for u even in 0..1).
constexpr std::uint32_t kNoiseMultiplier = 1664525U;
constexpr std::uint32_t kNoiseIncrement = 1013904223U;
constexpr std::uint32_t kNoiseSteps = 1U << 16U;
constexpr int kLeafPower = 3;
constexpr double kOpaque = 255.0;
constexpr float kCutoff = 0.5f;
constexpr ::Color kLeafGreen{60, 200, 40, 255};
constexpr float kPlaneSide = 10.0f;  // meters across the plane a card is made from
constexpr float kCardSide = 1.0f;
constexpr float kNear = 1.5f;  // meters from the camera: about a texel a pixel
constexpr float kFar = 24.0f;  // a sixteenth of that: drawn from about the fifth copy
constexpr int kTrace = 24;     // a pixel this much greener than red and blue shows a leaf
// The share of the card's pixels with a leaf far away, at least, of the share near: drawn from the
// smaller copies as they are made, far away it would have almost none.
constexpr double kKeptLeast = 0.6;
constexpr int kCutOutCard = 0;
constexpr int kOpaqueCard = 1;

bool green(::Color c) { return static_cast<int>(c.g) - std::max(c.r, c.b) > kTrace; }

// A picture of leaves: green, with noise for alpha, as a PNG.
ImageData leaves_picture() {
  Image image = GenImageColor(kLeavesSide, kLeavesSide, kLeafGreen);
  auto* rgba = static_cast<std::uint8_t*>(image.data);
  std::uint32_t noise = 1;
  for (int texel = 0; texel < kLeavesSide * kLeavesSide; ++texel) {
    noise = noise * kNoiseMultiplier + kNoiseIncrement;
    const double even = static_cast<double>((noise >> 16U) % kNoiseSteps) / kNoiseSteps;
    double alpha = 1.0;
    for (int power = 0; power < kLeafPower; ++power) alpha *= even;
    rgba[texel * 4 + 3] = static_cast<std::uint8_t>(alpha * kOpaque);
  }
  int size = 0;
  unsigned char* png = ExportImageToMemory(image, ".png", &size);
  ImageData data{std::vector<std::uint8_t>(png, png + size), ".png"};
  MemFree(png);
  UnloadImage(image);
  return data;
}

// A night lit only by an even ambient light: nothing but the card shows green.
NodeDesc ambient_night() {
  NodeDesc node;
  node.name = "Environment";
  node.props["environment"] = true;
  for (const char* color : {"sky_top", "sky_horizon", "ground_color", "fog_color"})
    node.props[color] = std::string("#000000");
  for (const char* off : {"fog_density", "bloom", "vignette", "sun_glow", "grain", "ambient_occlusion"})
    node.props[off] = 0.0;
  node.props["ambient"] = 1.0;
  return node;
}

// A card standing across the view, `distance` meters from the camera: of leaves, or opaque.
SceneDesc card(int material, float distance) {
  SceneDesc desc;
  desc.images = {leaves_picture()};
  MaterialDesc leaves;
  leaves.base_color_image = 0;
  leaves.alpha_mode = AlphaMode::Mask;
  leaves.alpha_cutoff = kCutoff;
  MaterialDesc opaque = leaves;
  opaque.alpha_mode = AlphaMode::Opaque;
  desc.materials = {leaves, opaque};
  desc.meshes = {test::cube_mesh(material)};
  desc.meshes[0].primitives[0] = make_primitive(PrimitiveShape::Plane);
  desc.meshes[0].primitives[0].material = material;
  NodeDesc standing;
  standing.name = "Card";
  standing.mesh = 0;
  standing.local.rotation = quat_from_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, kPi * kHalf);
  standing.local.scale = Vec3::one() * (kCardSide / kPlaneSide);
  desc.nodes = {test::camera_at({0.0f, 0.0f, distance}), standing, ambient_night()};
  return desc;
}

std::size_t green_pixels(RenderStage& stage, int material, float distance, const std::string& name) {
  const SceneDesc desc = card(material, distance);
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).find(green).count;
}

// The share of the card's pixels that show a leaf, `distance` meters away.
double leaf_share(RenderStage& stage, float distance, const std::string& name) {
  const std::size_t card_pixels = green_pixels(stage, kOpaqueCard, distance, name + "_opaque");
  REQUIRE(card_pixels > 0);
  return static_cast<double>(green_pixels(stage, kCutOutCard, distance, name)) / static_cast<double>(card_pixels);
}

}  // namespace

TEST_CASE("a card of cut-out leaves keeps its leaves far away, drawn from its smallest copies") {
  RenderStage stage;
  const double near = leaf_share(stage, kNear, "coverage_mips_near");
  const double far = leaf_share(stage, kFar, "coverage_mips_far");
  CHECK(near > 0.0);
  CHECK(far >= near * kKeptLeast);
}
