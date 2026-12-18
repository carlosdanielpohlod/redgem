// System test: thin cut-out blades seen from a few meters away, where their picture is read several
// levels down its smaller copies, drawn in a real window with several samples a pixel and without
// the frames before (what a moving view leans on): each blade stays a line, not a row of dots. Its
// edge is measured along it, in light: from one row of a blade to the next, the light varies
// little, and it is about what the blade's width gives.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/color_space.hpp"
#include "scene/scene_config.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

// The blades' picture: thin opaque blades, leaning a little, on nothing.
constexpr int kTexels = 1024;    // across the picture, and down
constexpr int kBlades = 16;      // across it, evenly
constexpr int kBladeTexels = 6;  // a blade's width: about a pixel, seen from the camera
constexpr int kLeanTexels = 24;  // how far a blade's top is to the side of its foot
constexpr int kBladeEvery = kTexels / kBlades;
constexpr int kBladeMargin = (kBladeEvery - kBladeTexels) / 2;  // texels from a blade's strip to it
constexpr ::Color kBladeColor{60, 200, 40, 255};
constexpr ::Color kNothing{0, 0, 0, 0};
constexpr float kCutoff = 0.5f;
constexpr int kHalving = 2;  // a side's middle is at half of it

// The card the picture is on, facing the camera: about 150 pixels across, so the picture is read
// between its second and third smaller copies (each blade about a pixel wide).
// The blades' glow, and the whole card's.
const redgem::Color kGlowColor{0.0f, 1.0f, 0.0f, 1.0f};
constexpr Vec3 kCameraAt{0.0f, 0.0f, 4.0f};
constexpr float kCardSide = 2.0f;      // meters
constexpr float kPlaneSide = 10.0f;    // meters across the plane a card is made from
constexpr float kDimGlow = 0.3f;       // dim enough that the tone curve keeps partial coverage apart from full
constexpr double kHighSamples = 2.0;   // the high quality's samples a pixel
constexpr double kUltraSamples = 4.0;  // a level's own, at ultra

// The rows measured: the card's middle, away from its top and bottom edges.
constexpr int kRowsAround = 60;    // pixels above and below the picture's middle
constexpr int kFaintest = 8;       // a pixel's green below this shows no blade
constexpr float kNoLight = 1e-6f;  // a blade this dim is not there
constexpr int kMiddleAround = 4;   // pixels round the whole card's middle its light is the mean of
// How much a blade's light may vary from row to row, at most (its rows' standard deviation over
// their mean). A blade broken into dots varies about as much as its mean: rows with all of it,
// rows with none. (Two samples a pixel cover a pixel by halves: a whole line varies about 0.26.)
constexpr float kMostRowVariation = 0.35f;
// The light of a row of the blades, of what their width would give whole: they are neither thinned
// away nor drawn wider than they are.
constexpr float kLeastKept = 0.75f;
constexpr float kMostKept = 1.15f;

// A picture of the blades, as a PNG.
ImageData blades_picture() {
  Image image = GenImageColor(kTexels, kTexels, kNothing);
  for (int y = 0; y < kTexels; ++y) {
    const int lean = kLeanTexels * y / kTexels;
    for (int blade = 0; blade < kBlades; ++blade) {
      ImageDrawRectangle(&image, blade * kBladeEvery + kBladeMargin + lean, y, kBladeTexels, 1, kBladeColor);
    }
  }
  int size = 0;
  unsigned char* png = ExportImageToMemory(image, ".png", &size);
  ImageData data{std::vector<std::uint8_t>(png, png + size), ".png"};
  MemFree(png);
  UnloadImage(image);
  return data;
}

// A black world with nothing lit but what glows, and `samples` a pixel.
NodeDesc dark_environment(double samples) {
  NodeDesc environment;
  environment.name = "Environment";
  environment.props = {{"environment", true}, {"msaa", samples}, {"atmosphere", false}};
  for (const char* black : {"sky_top", "sky_horizon", "ground_color"})
    environment.props[black] = std::string("#000000");
  for (const char* off : {"ambient", "bloom", "vignette", "grain", "sun_glow", "fog_density", "ambient_occlusion"})
    environment.props[off] = 0.0;
  return environment;
}

// Green blades cut out of the scene's first picture, glowing dimly.
MaterialDesc blades_material() {
  MaterialDesc blades = test::glowing_material(kGlowColor, kDimGlow);
  blades.base_color_image = 0;
  blades.alpha_mode = AlphaMode::Mask;
  blades.alpha_cutoff = kCutoff;
  return blades;
}

// The card, of `material`.
SceneDesc card_of(MaterialDesc material, double samples) {
  SceneDesc desc;
  desc.materials = {std::move(material)};
  desc.meshes = {test::cube_mesh(0)};
  desc.meshes[0].primitives[0] = make_primitive(PrimitiveShape::Plane);
  desc.meshes[0].primitives[0].material = 0;
  NodeDesc card;
  card.name = "Card";
  card.mesh = 0;
  card.local.rotation = quat_from_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, kPi * kHalf);
  card.local.scale = Vec3::one() * (kCardSide / kPlaneSide);
  desc.nodes = {test::camera_at(kCameraAt), card, dark_environment(samples)};
  return desc;
}

SceneDesc blades_card(double samples) {
  SceneDesc desc = card_of(blades_material(), samples);
  desc.images = {blades_picture()};
  return desc;
}

// The card glowing whole, with no cut-out: each of its pixels as bright as one a blade covers whole.
SceneDesc whole_card(double samples) {
  return card_of(test::glowing_material(kGlowColor, kDimGlow), samples);
}

// A pixel's green as light (the picture's is on the sRGB curve).
float green_light(::Color pixel) { return linear_from_srgb(static_cast<float>(pixel.g) / kMaxColorChannel); }

// The green light of each row of a picture between `left` and `right`, for the measured rows.
std::vector<float> row_greens(const Picture& picture, int left, int right) {
  std::vector<float> greens;
  const int middle = picture.height / kHalving;
  for (int y = middle - kRowsAround; y < middle + kRowsAround; ++y) {
    float green = 0.0f;
    for (int x = left; x < right; ++x) {
      const ::Color pixel = picture.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) +
                                           static_cast<std::size_t>(x)];
      if (pixel.g >= kFaintest) green += green_light(pixel);
    }
    greens.push_back(green);
  }
  return greens;
}

float mean_of(const std::vector<float>& values) {
  float sum = 0.0f;
  for (const float value : values) sum += value;
  return sum / static_cast<float>(values.size());
}

// Their standard deviation over their mean.
float variation_of(const std::vector<float>& values) {
  const float mean = mean_of(values);
  float squares = 0.0f;
  for (const float value : values) squares += (value - mean) * (value - mean);
  return std::sqrt(squares / static_cast<float>(values.size())) / std::max(mean, kNoLight);
}

// What the blades look like: how much a blade's rows vary (the mean over the blades), and the light
// of the blades' rows over that of a pixel covered whole across a blade's width.
struct BladeEdges {
  float row_variation = 0.0f;
  float kept = 0.0f;
};

// The blades of a picture, each in its own strip of columns: the card spans `card_pixels` across
// the picture's middle, and a pixel a blade covers whole has `whole_light`. (Not the picture's
// brightest pixel: a blade about a pixel wide may cover none whole, and would seem to keep more.)
BladeEdges blade_edges(const Picture& picture, float card_pixels, float whole_light) {
  const float every = card_pixels / static_cast<float>(kBlades);
  const float left = static_cast<float>(picture.width) * kHalf - card_pixels * kHalf;
  float variation = 0.0f;
  float light = 0.0f;
  for (int blade = 0; blade < kBlades; ++blade) {
    const auto from = static_cast<int>(std::lround(left + every * static_cast<float>(blade)));
    const auto to = static_cast<int>(std::lround(left + every * static_cast<float>(blade + 1)));
    const std::vector<float> greens = row_greens(picture, from, to);
    variation += variation_of(greens);
    light += mean_of(greens);
  }
  const float whole = whole_light * card_pixels * kBladeTexels / kTexels;
  return {variation / kBlades, light / kBlades / whole};
}

Picture drawn(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

// The mean green light of the pixels round the picture's middle.
float middle_light(const Picture& picture) {
  const int x0 = picture.width / kHalving;
  const int y0 = picture.height / kHalving;
  float sum = 0.0f;
  for (int y = y0 - kMiddleAround; y <= y0 + kMiddleAround; ++y) {
    for (int x = x0 - kMiddleAround; x <= x0 + kMiddleAround; ++x)
      sum += green_light(picture.pixels[static_cast<std::size_t>(y * picture.width + x)]);
  }
  const int side = kHalving * kMiddleAround + 1;
  return sum / static_cast<float>(side * side);
}

// The card's width on the picture, in pixels: as much of the view's height as it is of the height
// seen at its distance.
float card_pixels(const Picture& picture) {
  const float half_view = std::tan(degrees_to_radians(config::kDefaultFovYDegrees) * kHalf);
  return kCardSide / (kHalving * kCameraAt.z * half_view) * static_cast<float>(picture.height);
}

}  // namespace

// Grass and leaves a few meters away: blades about a pixel wide, read from the picture's smaller
// copies, whose alpha says how much of a pixel the blade covers. Sharpened at the cutoff as a
// near edge is, it was cut away wherever the blade fell between two pixels: the blade broke into
// dots and dashes that crawled as the view or the wind moved it.
TEST_CASE("thin cut-out blades a few meters away stay lines, not rows of dots, smoothed by the samples of a pixel") {
  for (const double samples : {kHighSamples, kUltraSamples}) {
    RenderStage stage;
    const std::string name = "thin_blades_" + std::to_string(static_cast<int>(samples));
    const Picture picture = drawn(stage, blades_card(samples), name);
    const Picture whole = drawn(stage, whole_card(samples), name + "_whole");
    const float whole_light = middle_light(whole);
    REQUIRE(whole_light > kNoLight);
    const BladeEdges edges = blade_edges(picture, card_pixels(picture), whole_light);
    MESSAGE("samples " << samples << ": rows vary " << edges.row_variation << ", light kept " << edges.kept);
    CHECK(edges.row_variation < kMostRowVariation);
    CHECK(edges.kept > kLeastKept);
    CHECK(edges.kept < kMostKept);
  }
}
