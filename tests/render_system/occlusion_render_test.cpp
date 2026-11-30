// System test: ambient occlusion drawn in a real window and read back as pixels. It darkens the
// light from all around in the creases, and leaves the sun's light alone.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string>

#include "render_system/render_stage.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{3.0f, 2.5f, 3.0f};
constexpr Vec3 kFloorSize{30.0f, 0.2f, 30.0f};
constexpr Vec3 kBoxSize{2.0f, 2.0f, 2.0f};
constexpr Vec3 kBoxAt{0.0f, 1.1f, 0.0f};  // standing on the floor: a crease all around it
constexpr Vec3 kSunAngles{-60.0f, 30.0f, 0.0f};
constexpr float kSunStrength = 3.0f;
constexpr float kNoSun = 0.0f;
constexpr double kOn = 1.0;
constexpr double kOff = 0.0;
constexpr int kSamePixel = 3;            // of 765: rounding, never occlusion
constexpr long long kNoticeably = 2000;  // summed over the picture's pixels, of 765 each

redgem::Color white() { return {1.0f, 1.0f, 1.0f, 1.0f}; }

NodeDesc box(const char* name, Vec3 at, Vec3 size) {
  NodeDesc node;
  node.name = name;
  node.mesh = 0;
  node.local.position = at;
  node.local.scale = size;
  return node;
}

NodeDesc sun_of(float strength) {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = strength;
  sun.local.rotation = quat_from_euler_degrees(kSunAngles);
  return sun;
}

// No air, no glow: only the surfaces' light, so occlusion is all that changes.
NodeDesc environment_of(double ambient, double occlusion) {
  NodeDesc environment;
  environment.name = "Environment";
  environment.props = {{"environment", true}, {"ambient", ambient}, {"ambient_occlusion", occlusion}};
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "sun_glow"}) environment.props[off] = kOff;
  environment.props["atmosphere"] = false;
  return environment;
}

// A matte white box on a matte white floor, a sun as strong as `sun`, and the sky's light `ambient`.
SceneDesc crease(float sun_strength, double ambient, double occlusion) {
  SceneDesc desc;
  MaterialDesc matte;
  matte.base_color = white();
  desc.materials = {matte};
  desc.meshes = {test::cube_mesh(0)};
  desc.nodes = {test::camera_at(kCameraAt), box("Floor", Vec3::zero(), kFloorSize), box("Box", kBoxAt, kBoxSize),
                sun_of(sun_strength), environment_of(ambient, occlusion)};
  return desc;
}

int luma(::Color c) { return c.r + c.g + c.b; }

test::Picture drawn(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

}  // namespace

TEST_CASE("ambient occlusion leaves the sun's light as its shadows leave it") {
  RenderStage stage;
  const test::Picture open = drawn(stage, crease(kSunStrength, kOff, kOff), "occlusion_sun_only_off");
  const test::Picture occluded = drawn(stage, crease(kSunStrength, kOff, kOn), "occlusion_sun_only_on");
  REQUIRE(open.pixels.size() == occluded.pixels.size());
  int most = 0;
  for (std::size_t i = 0; i < open.pixels.size(); ++i)
    most = std::max(most, std::abs(luma(open.pixels[i]) - luma(occluded.pixels[i])));
  CHECK(most <= kSamePixel);
}

TEST_CASE("ambient occlusion darkens the light from all around in the creases") {
  RenderStage stage;
  const test::Picture open = drawn(stage, crease(kNoSun, kOn, kOff), "occlusion_sky_only_off");
  const test::Picture occluded = drawn(stage, crease(kNoSun, kOn, kOn), "occlusion_sky_only_on");
  REQUIRE(open.pixels.size() == occluded.pixels.size());
  long long darker = 0;
  int brightened = 0;
  for (std::size_t i = 0; i < open.pixels.size(); ++i) {
    const int change = luma(open.pixels[i]) - luma(occluded.pixels[i]);
    darker += change;
    brightened = std::max(brightened, -change);
  }
  CHECK(darker > kNoticeably);
  CHECK(brightened <= kSamePixel);  // it only ever takes light away
}
