// System test: how a material's surface takes light, drawn in a real window. Cloth shows no glossy
// highlight where plain stuff of the same roughness does; skin warms the edge of its shade; a
// rough surface does not turn into a mirror of the sky at its rim.

#include <doctest/doctest.h>

#include <algorithm>
#include <string>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 3.0f};
constexpr Vec3 kSunBehindTheEye{-20.0f, 10.0f, 0.0f};  // degrees: a little above and to the side
constexpr Vec3 kSunFromTheSide{0.0f, 90.0f, 0.0f};     // degrees: from the right, the shade's edge down the middle
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kBallSize{1.6f, 1.6f, 1.6f};
constexpr float kGlossy = 0.35f;
constexpr float kRough = 0.85f;
constexpr redgem::Color kGrey{0.5f, 0.5f, 0.5f, 1.0f};
constexpr float kMiddle = 0.5f;
constexpr float kStep = 0.01f;           // of the picture's width, between the pixels read
constexpr float kShadeEdgeFrom = 0.40f;  // of the width: the dark side just past the shade's edge
constexpr float kShadeEdgeTo = 0.50f;
constexpr float kRimAt = 0.75f;  // of the width: where the ball's rim is, along the middle row
constexpr float kRimFrom = 0.70f;
constexpr int kWarmer = 6;               // skin's red over blue, past the edge, beyond plain's (of 255)
constexpr float kNoGlossyPeak = 0.8f;    // cloth's brightest is under this share of plain's
constexpr float kRimOverMiddle = 1.15f;  // a rough ball's rim is at most this many times as bright as its middle

int luma(::Color c) { return c.r + c.g + c.b; }

SceneDesc ball(float roughness, SurfaceKind surface, Vec3 sun_degrees) {
  SceneDesc desc;
  MaterialDesc material;
  material.base_color = kGrey;
  material.roughness = roughness;
  material.surface = surface;
  desc.materials = {material};
  MeshDesc mesh{"Ball", {make_primitive(PrimitiveShape::Sphere)}, {}, {}, {}};
  mesh.primitives[0].material = 0;
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += 3)
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  desc.meshes = {mesh};
  NodeDesc node;
  node.name = "Ball";
  node.mesh = 0;
  node.local.scale = kBallSize;
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  sun.local.rotation = quat_from_euler_degrees(sun_degrees);
  desc.nodes = {test::camera_at(kCameraAt), node, sun};
  return desc;
}

Picture draw(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

// The brightest pixel's luma along the middle row.
int brightest(const Picture& picture) {
  int found = 0;
  for (float x = 0.0f; x < 1.0f; x += kStep) found = std::max(found, luma(picture.at(x, kMiddle)));
  return found;
}

// How much redder than blue the dark side is, just past the shade's edge (summed along the row).
int warmth_past_the_edge(const Picture& picture) {
  int warmth = 0;
  for (float x = kShadeEdgeFrom; x < kShadeEdgeTo; x += kStep) {
    const ::Color c = picture.at(x, kMiddle);
    warmth += c.r - c.b;
  }
  return warmth;
}

// The rim's mean luma over the middle's, along the middle row.
float rim_over_middle(const Picture& picture) {
  int rim = 0;
  int count = 0;
  for (float x = kRimFrom; x < kRimAt; x += kStep) {
    rim += luma(picture.at(x, kMiddle));
    ++count;
  }
  const int middle = std::max(1, luma(picture.at(kMiddle, kMiddle)));
  return static_cast<float>(rim) / static_cast<float>(std::max(1, count)) / static_cast<float>(middle);
}

}  // namespace

TEST_CASE("cloth shows no glossy highlight where plain stuff as rough does") {
  RenderStage stage;
  const int plain = brightest(draw(stage, ball(kGlossy, SurfaceKind::Plain, kSunBehindTheEye), "surface_plain"));
  const int cloth = brightest(draw(stage, ball(kGlossy, SurfaceKind::Cloth, kSunBehindTheEye), "surface_cloth"));
  MESSAGE("brightest: plain ", plain, ", cloth ", cloth);
  CHECK(static_cast<float>(cloth) < static_cast<float>(plain) * kNoGlossyPeak);
}

TEST_CASE("skin warms the edge of its shade") {
  RenderStage stage;
  const int plain =
      warmth_past_the_edge(draw(stage, ball(kRough, SurfaceKind::Plain, kSunFromTheSide), "surface_plain_edge"));
  const int skin =
      warmth_past_the_edge(draw(stage, ball(kRough, SurfaceKind::Skin, kSunFromTheSide), "surface_skin_edge"));
  MESSAGE("warmth past the edge: plain ", plain, ", skin ", skin);
  CHECK(skin > plain + kWarmer);
}

TEST_CASE("a rough ball's rim is not a mirror of the sky") {
  RenderStage stage;
  const float rim =
      rim_over_middle(draw(stage, ball(kRough, SurfaceKind::Plain, kSunBehindTheEye), "surface_rough_rim"));
  MESSAGE("rim over middle: ", rim);
  CHECK(rim < kRimOverMiddle);
}
