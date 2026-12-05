// System test: a normal map bends the light on a surface seen at its usual size, where the tangent
// frame built from a pixel's derivatives is tiny, drawn in a real window.
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdlib>
#include <string>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, -3.0f};  // a ball a meter across fills about a third of the picture
constexpr std::size_t kCoordinates = 3;       // floats a position takes
constexpr float kSunStrength = 1.0f;
constexpr Vec3 kSunFromTheSide{-10.0f, 70.0f, 0.0f};  // degrees
constexpr float kMatte = 0.6f;
constexpr const char* kPng = ".png";
// A normal map's texel leaning about 18 degrees off the surface's own normal, mostly along it: as
// its bumps do.
constexpr ::Color kLeaningNormal{160, 128, 230, 255};
constexpr int kTurned = 6;                // a pixel's channels add up to change this much, at least
constexpr std::size_t kSomeTurned = 500;  // pixels the leaning normal turns, at least

MeshDesc ball_mesh() {
  MeshDesc mesh{"Ball", {make_primitive(PrimitiveShape::Sphere)}, {}, {}, {}};
  mesh.primitives[0].material = 0;
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += kCoordinates) {
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  }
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

ImageData solid_picture(::Color color) {
  Image image = GenImageColor(1, 1, color);
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, kPng, &count);
  ImageData data{{bytes, bytes + count}, kPng};
  MemFree(bytes);
  UnloadImage(image);
  return data;
}

// A matte white ball, lit by the sun alone, from the side; with a coating of `coat`.
SceneDesc ball(float coat) {
  SceneDesc desc;
  MaterialDesc material;
  material.roughness = kMatte;
  material.clearcoat.factor = coat;
  desc.materials = {material};
  desc.meshes = {ball_mesh()};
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
    desc.images = {solid_picture(kLeaningNormal)};
    const Picture leaning = drawn(stage, desc, "normal_map_leaning");
    CHECK(turned_pixels(flat, leaning) > kSomeTurned);
  }
}
