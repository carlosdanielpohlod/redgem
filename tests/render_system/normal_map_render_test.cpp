// System test: a normal map bends the light on a surface seen at its usual size, where the tangent
// frame built from a pixel's derivatives is tiny, and bends it the way glTF says (its green up the
// picture), drawn in a real window.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"
#include "scene/shapes/terrain.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, -3.0f};  // a ball a meter across fills about a third of the picture
constexpr float kSunStrength = 1.0f;
constexpr Vec3 kSunFromTheSide{-10.0f, 70.0f, 0.0f};  // degrees
constexpr float kMatte = 0.6f;
// A normal map's texel leaning about 18 degrees off the surface's own normal, mostly along it: as
// its bumps do.
constexpr ::Color kLeaningNormal{160, 128, 230, 255};
// A texel whose normal points into the surface: shown only where a frame bends it out.
constexpr ::Color kInwardNormal{128, 128, 100, 255};
constexpr int kTurned = 6;                // a pixel's channels add up to change this much, at least
constexpr std::size_t kSomeTurned = 500;  // pixels the leaning normal turns, at least
constexpr float kMidUv = 0.5f;

MeshDesc ball_mesh(bool still_uv) {
  MeshDesc mesh = test::shape_mesh(PrimitiveShape::Sphere, 0);
  auto& uv = mesh.primitives[0].texcoords;
  if (still_uv) std::fill(uv.begin(), uv.end(), kMidUv);
  return mesh;
}

NodeDesc environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props["environment"] = true;
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "sun_glow", "ambient", "shadows"})
    node.props[off] = 0.0;
  node.props["atmosphere"] = false;
  return node;
}

NodeDesc sun() {
  NodeDesc light;
  light.name = "Sun";
  light.light = LightDesc{};
  light.light->intensity = kSunStrength;
  light.local.rotation = quat_from_euler_degrees(kSunFromTheSide);
  return light;
}

// A matte white ball, lit by the sun alone, from the side; with a coating of `coat`.
SceneDesc ball(float coat, bool still_uv = false) {
  SceneDesc desc;
  MaterialDesc material;
  material.roughness = kMatte;
  material.clearcoat.factor = coat;
  desc.materials = {material};
  desc.meshes = {ball_mesh(still_uv)};
  NodeDesc node;
  node.name = "Ball";
  node.mesh = 0;
  desc.nodes = {test::camera_at(kCameraAt), node, sun(), environment()};
  return desc;
}

Picture drawn(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

std::size_t turned_pixels(const Picture& a, const Picture& b) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) {
    const int change = std::abs(a.pixels[i].r - b.pixels[i].r) + std::abs(a.pixels[i].g - b.pixels[i].g) +
                       std::abs(a.pixels[i].b - b.pixels[i].b);
    if (change >= kTurned) ++count;
  }
  return count;
}

}  // namespace

TEST_CASE("a normal map leaning a little turns the light on a surface seen at its usual size") {
  RenderStage stage;
  for (const float coat : {0.0f, 1.0f}) {  // without a coating and with one: each has its own shader
    INFO("coat: ", coat);
    SceneDesc desc = ball(coat);
    const Picture flat = drawn(stage, desc, "normal_map_flat");
    desc.materials[0].normal_image = 0;
    desc.images = {test::solid_picture(kLeaningNormal)};
    const Picture leaning = drawn(stage, desc, "normal_map_leaning");
    CHECK(turned_pixels(flat, leaning) > kSomeTurned);
  }
}

TEST_CASE("a normal map on a surface whose UV never changes leaves its normal as it is") {
  RenderStage stage;
  for (const float coat : {0.0f, 1.0f}) {
    INFO("coat: ", coat);
    SceneDesc desc = ball(coat, true);
    const Picture plain = drawn(stage, desc, "normal_map_still_plain");
    desc.materials[0].normal_image = 0;
    desc.images = {test::solid_picture(kInwardNormal)};
    const Picture mapped = drawn(stage, desc, "normal_map_still_mapped");
    CHECK(turned_pixels(plain, mapped) == 0);
  }
}

// --- Which way a normal map bends ---------------------------------------------------------------

namespace {

// A bump chart: a dome raised in the middle of a picture, its normals glTF's way (X toward the
// picture's right, Y toward its top).
constexpr int kChartSide = 64;
constexpr float kDomeRadius = 0.4f * kChartSide;  // texels
constexpr float kChartMiddle = 0.5f * kChartSide;
constexpr float kByteHalf = 127.5f;  // a normal's -1..1 stored as 0..255
constexpr unsigned char kOpaque = 255;
constexpr Vec3 kChartCamera{0.0f, 0.0f, 2.0f};
constexpr float kQuadHalf = 0.5f;  // meters: the chart is a meter across
// Bands on the picture across the dome's slopes, as a share of the picture from its middle.
constexpr float kPictureMiddle = 0.5f;
constexpr float kSlopeNear = 0.03f;
constexpr float kSlopeFar = 0.1f;
constexpr float kBandHalfWidth = 0.04f;
constexpr int kClearlyBrighter = 30;  // a band's channels add up to this much more, at least
constexpr std::size_t kQuadCorners = 4;

std::uint8_t byte_of(float component) { return static_cast<std::uint8_t>(std::lround((component + 1.0f) * kByteHalf)); }

// The dome's normal at a texel; straight out off the dome.
Vec3 dome_normal(int column, int row) {
  const float right = (static_cast<float>(column) + kPictureMiddle - kChartMiddle) / kDomeRadius;
  const float up = (kChartMiddle - static_cast<float>(row) - kPictureMiddle) / kDomeRadius;
  const float out = 1.0f - right * right - up * up;
  if (out <= 0.0f) return {0.0f, 0.0f, 1.0f};
  return {right, up, std::sqrt(out)};
}

ImageData dome_chart() {
  constexpr const char* kPng = ".png";
  Image image = GenImageColor(kChartSide, kChartSide, ::Color{0, 0, 0, kOpaque});
  for (int row = 0; row < kChartSide; ++row) {
    for (int column = 0; column < kChartSide; ++column) {
      const Vec3 n = dome_normal(column, row);
      ImageDrawPixel(&image, column, row, ::Color{byte_of(n.x), byte_of(n.y), byte_of(n.z), kOpaque});
    }
  }
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, kPng, &count);
  ImageData data{{bytes, bytes + count}, kPng};
  MemFree(bytes);
  UnloadImage(image);
  return data;
}

// A square facing the camera (+Z), its picture upright as glTF lays it: V down the picture.
MeshDesc chart_quad() {
  PrimitiveDesc quad;
  quad.positions = {-kQuadHalf, kQuadHalf,  0.0f, -kQuadHalf, -kQuadHalf, 0.0f,
                    kQuadHalf,  -kQuadHalf, 0.0f, kQuadHalf,  kQuadHalf,  0.0f};
  quad.texcoords = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f};
  for (std::size_t i = 0; i < kQuadCorners; ++i) quad.normals.insert(quad.normals.end(), {0.0f, 0.0f, 1.0f});
  quad.indices = {0, 1, 2, 0, 2, 3};
  quad.material = 0;
  return MeshDesc{"Chart", {quad}, mesh_bounds_of(quad), {}, {}};
}

NodeDesc sun_toward(Vec3 travel) {
  NodeDesc light = sun();
  light.local.rotation = quat_look_rotation(normalize(travel), Vec3::forward());
  return light;
}

// The chart lit by the sun alone, its light travelling `travel`; with a coating of `coat`.
SceneDesc lit_chart(Vec3 travel, float coat) {
  SceneDesc desc;
  MaterialDesc material;
  material.roughness = kMatte;
  material.clearcoat.factor = coat;
  material.normal_image = 0;
  if (coat > 0.0f) material.clearcoat.normal_image = 0;  // the coat's own normal bent by the same chart
  desc.materials = {material};
  desc.meshes = {chart_quad()};
  desc.images = {dome_chart()};
  NodeDesc node;
  node.name = "Chart";
  node.mesh = 0;
  desc.nodes = {test::camera_at(kChartCamera), node, sun_toward(travel), environment()};
  return desc;
}

struct Box {
  float left, right, top, bottom;  // as shares of the picture
};

// How bright a box of the picture is: its pixels' channels added up, on average.
int box_light(const Picture& picture, Box box) {
  const float step = 1.0f / static_cast<float>(picture.width);
  int total = 0;
  int count = 0;
  for (float down = box.top; down <= box.bottom; down += step) {
    for (float across = box.left; across <= box.right; across += step) {
      const ::Color c = picture.at(across, down);
      total += c.r + c.g + c.b;
      ++count;
    }
  }
  return total / std::max(count, 1);
}

constexpr float kBandLow = kPictureMiddle - kBandHalfWidth;
constexpr float kBandHigh = kPictureMiddle + kBandHalfWidth;
constexpr Box kDomeTop{kBandLow, kBandHigh, kPictureMiddle - kSlopeFar, kPictureMiddle - kSlopeNear};
constexpr Box kDomeBottom{kBandLow, kBandHigh, kPictureMiddle + kSlopeNear, kPictureMiddle + kSlopeFar};
constexpr Box kDomeLeft{kPictureMiddle - kSlopeFar, kPictureMiddle - kSlopeNear, kBandLow, kBandHigh};
constexpr Box kDomeRight{kPictureMiddle + kSlopeNear, kPictureMiddle + kSlopeFar, kBandLow, kBandHigh};
constexpr Vec3 kFromAbove{0.0f, -1.0f, -1.0f};  // the sun's light travelling down onto the chart
constexpr Vec3 kFromTheRight{-1.0f, 0.0f, -1.0f};

// The chart with tangents of its own (along +X, as its picture runs) and one shape key, "Turn",
// that moves nothing but turns every tangent to +Y, shown `weight` of the way.
MeshDesc tangent_chart(float weight) {
  MeshDesc mesh = chart_quad();
  PrimitiveDesc& quad = mesh.primitives.front();
  for (std::size_t i = 0; i < kQuadCorners; ++i) quad.tangents.insert(quad.tangents.end(), {1.0f, 0.0f, 0.0f, 1.0f});
  MorphTarget turn;
  turn.positions.assign(kQuadCorners * 3, 0.0f);
  for (std::size_t i = 0; i < kQuadCorners; ++i) turn.tangents.insert(turn.tangents.end(), {-1.0f, 1.0f, 0.0f});
  quad.targets = {turn};
  mesh.target_names = {"Turn"};
  mesh.target_weights = {weight};
  return mesh;
}

// The tangent chart lit by the sun from the right, its key shown `weight` of the way; with a
// coating of `coat`.
SceneDesc lit_tangent_chart(float weight, float coat) {
  SceneDesc desc = lit_chart(kFromTheRight, coat);
  desc.meshes = {tangent_chart(weight)};
  return desc;
}

// Whether the dome, lit along `travel`, shows its `lit` side clearly brighter than its `shaded` one.
// (The picture is kept as `name`.)
bool lit_toward(RenderStage& stage, Vec3 travel, float coat, Box lit, Box shaded, const std::string& name) {
  const Picture picture = drawn(stage, lit_chart(travel, coat), name);
  return box_light(picture, lit) > box_light(picture, shaded) + kClearlyBrighter;
}

}  // namespace

TEST_CASE("a shape key turns a normal map's frame with the mesh's tangents") {
  RenderStage stage;
  for (const float coat : {0.0f, 1.0f}) {  // without a coating and with one: each has its own shader
    INFO("coat: ", coat);
    const std::string coating = coat > 0.0f ? "_coated" : "";
    // As modeled, the tangents run along +X: lit from the right, the dome's top and bottom slopes
    // lean neither toward the sun nor away, and light alike.
    const Picture modeled = drawn(stage, lit_tangent_chart(0.0f, coat), "normal_map_tangent_modeled" + coating);
    CHECK(box_light(modeled, kDomeBottom) <= box_light(modeled, kDomeTop) + kClearlyBrighter);
    // The key whole turns every tangent to +Y, so the map's up-the-picture lean now points to the
    // left: the top slope turns away from the sun on the right and the bottom slope toward it.
    const Picture turned = drawn(stage, lit_tangent_chart(1.0f, coat), "normal_map_tangent_turned" + coating);
    CHECK(box_light(turned, kDomeBottom) > box_light(turned, kDomeTop) + kClearlyBrighter);
    CHECK(turned_pixels(modeled, turned) > kSomeTurned);
  }
}

TEST_CASE("a raised dome on a normal map lights as raised: its side toward the sun the brighter") {
  RenderStage stage;
  for (const float coat : {0.0f, 1.0f}) {
    INFO("coat: ", coat);
    const std::string coating = coat > 0.0f ? "_coated" : "";
    CHECK(lit_toward(stage, kFromAbove, coat, kDomeTop, kDomeBottom, "normal_map_dome_from_above" + coating));
    CHECK(lit_toward(stage, kFromTheRight, coat, kDomeRight, kDomeLeft, "normal_map_dome_from_right" + coating));
  }
}
