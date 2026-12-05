// System test: a material lit as skin (`shading = "skin"`) lets the sun wrap past its shadow edge,
// reddened, and never shines as a polished surface does, drawn in a real window.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <utility>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, -3.0f};
constexpr std::size_t kCoordinates = 3;  // floats a position takes
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kSunFromTheSide{-10.0f, 70.0f, 0.0f};  // degrees: its shadow edge runs down the ball
constexpr float kPolished = 0.045f;                   // the smoothest roughness a material has
constexpr float kMatte = 0.5f;
constexpr int kRedder = 12;          // a pixel is reddened when its red is up by this much, at least
constexpr std::size_t kSomeWrap = 200;  // pixels past the shadow edge the light wraps to, at least
constexpr int kShining = 600;        // the sum of the channels of a highlight's pixel is above this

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

// A ball of `material`, lit by the sun alone, from the side.
SceneDesc ball_of(MaterialDesc material) {
  SceneDesc desc;
  desc.materials = {std::move(material)};
  desc.meshes = {ball_mesh()};
  NodeDesc ball;
  ball.name = "Ball";
  ball.mesh = 0;
  desc.nodes = {test::camera_at(kCameraAt), ball, sun(), environment()};
  return desc;
}

MaterialDesc material(redgem::Color color, float roughness, bool skin) {
  MaterialDesc out;
  out.base_color = color;
  out.roughness = roughness;
  out.skin = skin;
  return out;
}

Picture drawn(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

int luma(::Color c) { return c.r + c.g + c.b; }

std::size_t shining(const Picture& picture) {
  std::size_t count = 0;
  for (const ::Color pixel : picture.pixels) {
    if (luma(pixel) > kShining) ++count;
  }
  return count;
}

}  // namespace

TEST_CASE("skin lets the light wrap past its shadow edge, red the farthest") {
  RenderStage stage;
  const redgem::Color white{1.0f, 1.0f, 1.0f, 1.0f};
  const Picture plain = drawn(stage, ball_of(material(white, kMatte, false)), "skin_wrap_plain");
  const Picture skin = drawn(stage, ball_of(material(white, kMatte, true)), "skin_wrap_skin");
  std::size_t reddened = 0;
  for (std::size_t i = 0; i < skin.pixels.size(); ++i) {
    const ::Color was = plain.pixels[i];
    const ::Color is = skin.pixels[i];
    const bool wrapped_red = is.r >= was.r + kRedder && is.r >= is.b + kRedder;
    if (wrapped_red) ++reddened;
  }
  CHECK(reddened > kSomeWrap);
}

TEST_CASE("skin never shines as a polished surface does: its highlight is soft and wide") {
  RenderStage stage;
  const redgem::Color black{0.0f, 0.0f, 0.0f, 1.0f};  // the highlight alone
  const Picture plain = drawn(stage, ball_of(material(black, kPolished, false)), "skin_shine_plain");
  const Picture skin = drawn(stage, ball_of(material(black, kPolished, true)), "skin_shine_skin");
  CHECK(shining(skin) > shining(plain));
}

