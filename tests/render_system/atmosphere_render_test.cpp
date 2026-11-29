// System test: the air (Environment::atmosphere) drawn in a real window and read back as pixels.
// Its sky is blue overhead and paler at the horizon, clouds whiten it, the sun low in it lights
// the ground redder than high, and far things take on its color.
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <utility>

#include "render_system/render_stage.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr float kMiddle = 0.5f;
constexpr double kNone = 0.0;
constexpr double kOvercast = 1.0;
constexpr float kSunStrength = 3.0f;
constexpr float kHighSun = 60.0f;  // degrees over the horizon
constexpr float kLowSun = 4.0f;
constexpr Vec3 kEye{0.0f, 2.0f, 0.0f};
constexpr Vec3 kFloorSize{400.0f, 0.1f, 400.0f};
constexpr Vec3 kWallSize{2000.0f, 2000.0f, 1.0f};
constexpr float kFarWall = 900.0f;  // meters ahead
constexpr double kFarReach = 40.0;  // aerial_perspective: 900 m of the world as 36 km of air
constexpr int kNoticeably = 12;     // of 255 a channel
constexpr redgem::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};

// The air's sky alone, with none of the picture's other effects in the way.
NodeDesc air_of(PropertyMap more) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(more);
  node.props["environment"] = true;
  node.props["atmosphere"] = true;
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "ambient_occlusion"}) node.props[off] = kNone;
  return node;
}

NodeDesc sun_at(float degrees_up) {
  const float up = degrees_to_radians(degrees_up);
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  const Vec3 travel{0.0f, -std::sin(up), -std::cos(up)};  // from behind the eye, toward -Z
  sun.local.rotation = quat_look_rotation(travel, Vec3::up());
  return sun;
}

NodeDesc camera_looking(Vec3 forward, Vec3 up) {
  NodeDesc camera = test::camera_at(kEye);
  camera.local.rotation = quat_look_rotation(forward, up);
  return camera;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

// The sky overhead, nothing else in the view.
SceneDesc sky_overhead(PropertyMap air) {
  SceneDesc desc;
  desc.nodes = {camera_looking(Vec3{0.0f, 1.0f, -0.01f}, Vec3{0.0f, 0.0f, -1.0f}), sun_at(kHighSun),
                air_of(std::move(air))};
  return desc;
}

// A matte white floor under the eye, the sun `degrees_up`.
SceneDesc floor_under(float degrees_up) {
  SceneDesc desc;
  MaterialDesc matte;
  matte.base_color = kWhite;
  desc.materials = {matte};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc floor;
  floor.name = "Floor";
  floor.mesh = 0;
  floor.local.scale = kFloorSize;
  desc.nodes = {camera_looking(Vec3{0.0f, -1.0f, -0.01f}, Vec3{0.0f, 0.0f, -1.0f}), floor, sun_at(degrees_up),
                air_of({{"ambient", kNone}})};
  return desc;
}

// A black wall far ahead, filling the view, seen through the air reaching `reach` times as far.
SceneDesc far_wall(double reach) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(kBlack, 0.0f)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = 0;
  wall.local.position = Vec3{0.0f, kEye.y, -kFarWall};
  wall.local.scale = kWallSize;
  desc.nodes = {camera_looking(Vec3{0.0f, 0.0f, -1.0f}, Vec3::up()), wall, sun_at(kHighSun),
                air_of({{"aerial_perspective", reach}, {"clouds", kNone}})};
  return desc;
}

int saturation(::Color c) { return static_cast<int>(c.b) - static_cast<int>(c.r); }

}  // namespace

TEST_CASE("the air's sky is blue overhead") {
  RenderStage stage;
  const ::Color overhead = middle_of(stage, sky_overhead({{"clouds", kNone}}), "air_sky_overhead");
  CHECK(saturation(overhead) > kNoticeably);
}

TEST_CASE("clouds that cover the sky whiten it") {
  RenderStage stage;
  const ::Color clear = middle_of(stage, sky_overhead({{"clouds", kNone}}), "air_sky_clear");
  const ::Color overcast = middle_of(stage, sky_overhead({{"clouds", kOvercast}}), "air_sky_overcast");
  CHECK(saturation(overcast) + kNoticeably < saturation(clear));
}

TEST_CASE("a low sun lights the ground redder than a high one") {
  RenderStage stage;
  const ::Color high = middle_of(stage, floor_under(kHighSun), "air_ground_high_sun");
  const ::Color low = middle_of(stage, floor_under(kLowSun), "air_ground_low_sun");
  const float high_warmth = static_cast<float>(high.r) / std::max(1.0f, static_cast<float>(high.b));
  const float low_warmth = static_cast<float>(low.r) / std::max(1.0f, static_cast<float>(low.b));
  CHECK(low_warmth > high_warmth);
}

TEST_CASE("far things take on the air's light") {
  RenderStage stage;
  const ::Color near = middle_of(stage, far_wall(kNone), "air_far_wall_no_reach");
  const ::Color far = middle_of(stage, far_wall(kFarReach), "air_far_wall_hazed");
  CHECK(far.b > near.b + kNoticeably);
  CHECK(far.b >= far.r);  // the air's own light is blue
}
