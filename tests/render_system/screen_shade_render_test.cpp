// System test: the camera's ambient occlusion darkens only the ambient light, and its contact
// shadows only the sun, each read by the next frame's lit pass, drawn in a real window.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{-3.0f, 5.0f, -3.0f};  // above the block, on the side its shadow falls
constexpr std::size_t kCoordinates = 3;        // floats a position takes
constexpr Vec3 kBlockSize{2.0f, 1.0f, 2.0f};   // meters
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kSunFromTheSide{-25.0f, 30.0f, 0.0f};  // degrees: low, casting the block's shadow beside it
constexpr int kLit = 300;                             // the sum of a sunlit pixel's channels is above this
constexpr int kDark = 120;                            // ... and of a pixel the sun does not reach, below this
constexpr std::size_t kSomeCrease = 50;               // pixels the occlusion darkens around the block's foot, at least
constexpr int kDarkened = 10;                         // ... each by this much at least
constexpr float kUnchanged = 0.01f;                   // a mean dimming below this is none, but for the noise
constexpr std::size_t kSomeContact = 20;              // pixels the contact shadows darken, at least

MeshDesc plane_mesh() {
  MeshDesc mesh{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}};
  mesh.primitives[0].material = 0;
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += kCoordinates) {
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  }
  return mesh;
}

NodeDesc environment_of(PropertyMap props) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(props);
  node.props["environment"] = true;
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "sun_glow"}) node.props[off] = 0.0;
  node.props["atmosphere"] = false;
  return node;
}

NodeDesc sun_of(float strength) {
  NodeDesc light;
  light.name = "Sun";
  light.light = LightDesc{};
  light.light->intensity = strength;
  light.local.rotation = quat_from_euler_degrees(kSunFromTheSide);
  return light;
}

// A white block standing on white ground, seen from above, lit by a sun of `sun` strength and the
// environment's ambient light.
SceneDesc block_on_the_ground(float sun, PropertyMap environment) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {plane_mesh(), test::cube_mesh(0)};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = 0;
  NodeDesc block;
  block.name = "Block";
  block.mesh = 1;
  block.local.position = {0.0f, kBlockSize.y * kHalf, 0.0f};
  block.local.scale = kBlockSize;
  desc.nodes = {test::camera_at(kCameraAt), ground, block, sun_of(sun), environment_of(std::move(environment))};
  return desc;
}

// The second frame of the scene: the first draws the occlusion the second reads.
Picture settled(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  stage.draw(scene, name);
  return stage.draw(scene, name);
}

int luma(::Color c) { return c.r + c.g + c.b; }

// How much darker `shut` is than `open` at `pixels`, as a share of `open`'s brightness, on average.
float mean_dimming(const Picture& open, const Picture& shut, const std::vector<std::size_t>& pixels) {
  float total = 0.0f;
  for (const std::size_t i : pixels) {
    const auto before = static_cast<float>(luma(open.pixels[i]));
    total += (before - static_cast<float>(luma(shut.pixels[i]))) / before;
  }
  return total / static_cast<float>(pixels.size());
}

PropertyMap with_occlusion(PropertyMap environment, double amount) {
  environment["ambient_occlusion"] = amount;
  return environment;
}

}  // namespace

TEST_CASE("ambient occlusion leaves the sunlit ground away from creases as bright as it was") {
  RenderStage stage;
  const PropertyMap sky_only{{"ambient", 1.0}, {"shadows", 0.0}};
  const PropertyMap sun_only{{"ambient", 0.0}};
  const Picture sky_open = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 0.0)), "open_sky_off");
  const Picture sky_shut = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 1.0)), "open_sky_on");
  const Picture sun_open =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(sun_only, 0.0)), "open_sun_off");
  const Picture sun_shut =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(sun_only, 1.0)), "open_sun_on");
  std::vector<std::size_t> open;  // in the sun, and not darkened by the occlusion of the sky's light
  for (std::size_t i = 0; i < sky_open.pixels.size(); ++i) {
    const bool in_crease = luma(sky_shut.pixels[i]) + kDarkened <= luma(sky_open.pixels[i]);
    if (!in_crease && luma(sun_open.pixels[i]) >= kLit) open.push_back(i);
  }
  REQUIRE(open.size() > kSomeCrease);
  CHECK(mean_dimming(sun_open, sun_shut, open) < kUnchanged);
}

TEST_CASE("ambient occlusion darkens the ambient light in the crease at a block's foot") {
  RenderStage stage;
  const PropertyMap sky_only{{"ambient", 1.0}, {"shadows", 0.0}};
  const Picture without = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 0.0)), "shade_sky_off");
  const Picture with = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 1.0)), "shade_sky_on");
  std::size_t darker = 0;
  for (std::size_t i = 0; i < with.pixels.size(); ++i) {
    if (luma(with.pixels[i]) + kDarkened <= luma(without.pixels[i])) ++darker;
  }
  CHECK(darker > kSomeCrease);
}

TEST_CASE("contact shadows darken the sun where something stands right in its way") {
  RenderStage stage;
  const PropertyMap no_shadow_map{{"ambient", 0.0}, {"shadows", 0.0}};
  const Picture without =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(no_shadow_map, 0.0)), "contact_off");
  const Picture with =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(no_shadow_map, 1.0)), "contact_on");
  std::size_t shadowed = 0;
  for (std::size_t i = 0; i < with.pixels.size(); ++i) {
    const bool newly_dark = luma(with.pixels[i]) < kDark && luma(without.pixels[i]) >= kLit;
    if (newly_dark) ++shadowed;
  }
  CHECK(shadowed > kSomeContact);
}
