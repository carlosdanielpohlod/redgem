// Water holding up the bodies of a running game, the camera seeing from under it, and the Water
// module scripts ask where it is.

#include <doctest/doctest.h>

#include <mruby.h>
#include <mruby/string.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "physics/buoyancy.hpp"
#include "scene/shapes/primitives.hpp"
#include "scene/water_waves.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {

constexpr int kSettleFrames = 900;  // fifteen seconds of fixed steps
constexpr float kCubeHalf = 0.5f;   // the cube primitive's
constexpr float kDepthTolerance = 0.06f;
constexpr Vec3 kDropFrom{0.0f, 2.0f, 0.0f};
constexpr double kLightDensity = 250.0;
constexpr double kStoneDensity = 2500.0;
constexpr float kSunkBelow = -3.0f;

MeshDesc mesh_of(PrimitiveShape shape, int material) {
  MeshDesc mesh;
  mesh.primitives = {make_primitive(shape)};
  mesh.primitives[0].material = material;
  const auto& positions = mesh.primitives[0].positions;
  constexpr std::size_t kPositionChannels = 3;
  for (std::size_t i = 0; i < positions.size(); i += kPositionChannels) mesh.bounds.include(vec3_from(&positions[i]));
  return mesh;
}

// A ten meter pond at height 0 with no collider, and a cube of `density` dropped into it.
SceneDesc pond_with(const std::string& body, std::optional<double> density) {
  SceneDesc desc;
  MaterialDesc material;
  material.water.enabled = true;
  desc.materials = {material};
  desc.meshes = {mesh_of(PrimitiveShape::Plane, 0), mesh_of(PrimitiveShape::Cube, kNoIndex)};
  NodeDesc pond;
  pond.name = "Pond";
  pond.mesh = 0;
  NodeDesc cube;
  cube.name = "Body";
  cube.mesh = 1;
  cube.local.position = kDropFrom;
  cube.props["body"] = body;
  if (density) cube.props["density"] = *density;
  desc.nodes = {pond, cube};
  return desc;
}

std::unique_ptr<Engine> engine_for(const SceneDesc& desc) {
  EngineOptions options;
  options.game_dir = test::fixture("games/sandbox");
  options.scene = &desc;
  options.fixed_step = true;
  auto created = Engine::create(options);
  if (const auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

float settled_height(const SceneDesc& desc) {
  auto engine = engine_for(desc);
  for (int i = 0; i < kSettleFrames; ++i) engine->frame(config::kDefaultFixedDeltaSeconds);
  return engine->scene().world_transform(engine->scene().find("Body")).position.y;
}

std::string ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "water_test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  return RSTRING_PTR(mrb_obj_as_string(engine.scripts().vm().state(), result.value));
}

}  // namespace

TEST_CASE("a dropped body floats at the depth its density says, a dense one sinks") {
  CHECK(settled_height(pond_with("dynamic", std::nullopt)) ==
        doctest::Approx(0.0f).epsilon(kDepthTolerance));  // half under: its middle at the surface
  const float light = settled_height(pond_with("dynamic", kLightDensity));
  const float under = floating_fraction(static_cast<float>(kLightDensity)) * kCubeHalf * kTwo;
  CHECK(light - kCubeHalf == doctest::Approx(-under).epsilon(kDepthTolerance));
  CHECK(settled_height(pond_with("dynamic", kStoneDensity)) < kSunkBelow);
}

namespace {

constexpr int kWatchedFrames = 600;  // ten seconds
constexpr float kSwellHeight = 0.8f;
constexpr float kSwellLength = 14.0f;

WaterDesc swell() {
  WaterDesc water;
  water.enabled = true;
  water.wave_height = kSwellHeight;
  water.wavelength = kSwellLength;
  return water;
}

struct Ride {
  float lowest = kSwellHeight;
  float highest = -kSwellHeight;
  float farthest = 0.0f;  // from the waves' surface over its middle
};

// How the body of a pond goes once it has settled.
Ride ridden(Engine& engine, const WaterDesc& water) {
  Ride ride;
  for (int i = 0; i < kSettleFrames + kWatchedFrames; ++i) {
    engine.frame(config::kDefaultFixedDeltaSeconds);
    if (i < kSettleFrames) continue;
    const Vec3 at = engine.scene().world_transform(engine.scene().find("Body")).position;
    const double seconds = std::stod(ruby(engine, "Time.elapsed"));
    ride.lowest = std::min(ride.lowest, at.y);
    ride.highest = std::max(ride.highest, at.y);
    ride.farthest = std::max(ride.farthest, std::fabs(at.y - water_heave(water, at.x, at.z, seconds).height));
  }
  return ride;
}

}  // namespace

TEST_CASE("a floating body rides the waves: up and down with the surface drawn round it") {
  SceneDesc desc = pond_with("dynamic", std::nullopt);
  desc.materials[0].water = swell();
  const Ride ride = ridden(*engine_for(desc), swell());
  CHECK(ride.highest - ride.lowest > kSwellHeight * kHalf);
  CHECK(ride.farthest < kSwellHeight * 0.25f);  // half under: its middle stays by the surface
}

TEST_CASE("waves wake a floating body a script put to sleep; water without any leaves it asleep") {
  constexpr int kLaterFrames = 120;  // two seconds
  const auto sleeps = [](float wave_height, float speed = 1.0f) {
    SceneDesc desc = pond_with("dynamic", std::nullopt);
    desc.materials[0].water.wave_height = wave_height;
    desc.materials[0].water.speed = speed;
    auto engine = engine_for(desc);
    for (int i = 0; i < kSettleFrames; ++i) engine->frame(config::kDefaultFixedDeltaSeconds);
    const ObjectId body = engine->scene().find("Body");
    engine->physics().set_sleeping(body, true);
    for (int i = 0; i < kLaterFrames; ++i) engine->frame(config::kDefaultFixedDeltaSeconds);
    return engine->physics().sleeping(body);
  };
  CHECK(sleeps(0.0f));
  CHECK(sleeps(kWaterWaveHeight, 0.0f));  // (waves that stand still)
  CHECK_FALSE(sleeps(kWaterWaveHeight));
}

TEST_CASE("scripts ask where the water is with its waves on, as the bodies float on them") {
  SceneDesc desc = pond_with("dynamic", std::nullopt);
  desc.materials[0].water = swell();
  auto engine = engine_for(desc);
  for (int i = 0; i < kSettleFrames; ++i) engine->frame(config::kDefaultFixedDeltaSeconds);
  const double seconds = std::stod(ruby(*engine, "Time.elapsed"));
  const float surface = std::stof(ruby(*engine, "Water.height_at(0.0, 0.0)"));
  const float calm = engine->scene().world_transform(engine->scene().find("Pond")).position.y;
  CHECK(surface == doctest::Approx(calm + water_heave(swell(), 0.0f, 0.0f, seconds).height).epsilon(1e-4));
  CHECK(std::stof(ruby(*engine, "Water.depth_at(Vector3.new(0, -1, 0))")) == doctest::Approx(surface + 1.0f));
}

TEST_CASE("a script changes a body's density and it floats or sinks at the new one") {
  auto engine = engine_for(pond_with("dynamic", kLightDensity));
  const auto height = [&] { return engine->scene().world_transform(engine->scene().find("Body")).position.y; };
  const auto settle = [&] {
    for (int i = 0; i < kSettleFrames; ++i) engine->frame(config::kDefaultFixedDeltaSeconds);
  };
  CHECK(ruby(*engine, "Scene.find('Body').rigidbody.density") == "250.0");
  settle();
  CHECK(height() > 0.0f);  // a quarter under: its middle above the surface
  ruby(*engine, "Scene.find('Body').rigidbody.density = 2500");
  CHECK(ruby(*engine, "Scene.find('Body').rigidbody.density") == "2500.0");
  settle();
  CHECK(height() < kSunkBelow);
  ruby(*engine, "Scene.find('Body').rigidbody.density = 250");
  settle();
  CHECK(height() > 0.0f);  // and back up again
  const RubyResult refused = engine->scripts().eval("Scene.find('Body').rigidbody.density = 0", "water_test.rb");
  CHECK_FALSE(refused.ok);
  CHECK(refused.error.find("density") != std::string::npos);
  CHECK(ruby(*engine, "Scene.find('Body').rigidbody.density") == "250.0");  // refused: unchanged
}

TEST_CASE("kinematic bodies are left where scripts put them") {
  CHECK(settled_height(pond_with("kinematic", std::nullopt)) == doctest::Approx(kDropFrom.y));
}

TEST_CASE("scripts ask where the water is: its height, how deep a point is, and whether it is under") {
  SceneDesc calm = pond_with("kinematic", std::nullopt);
  calm.materials[0].water.wave_height = 0.0f;
  auto engine = engine_for(calm);
  engine->frame(config::kDefaultFixedDeltaSeconds);
  CHECK(ruby(*engine, "Water.height_at(1, -2)") == "0.0");
  CHECK(ruby(*engine, "Water.height_at(20, 0).inspect") == "nil");
  CHECK(ruby(*engine, "Water.under?(Vector3.new(0, -1, 0))") == "true");
  CHECK(ruby(*engine, "Water.under?(Vector3.new(0, 1, 0))") == "false");
  CHECK(ruby(*engine, "Water.under?(Vector3.new(30, -1, 0))") == "false");
  CHECK(ruby(*engine, "Water.depth_at(Vector3.new(0, -1.5, 0))") == "1.5");
  CHECK(ruby(*engine, "Water.depth_at([30, 0, 0]).inspect") == "nil");
}

TEST_CASE("a world just made has its water before its first step, for its scripts' first calls") {
  auto engine = engine_for(pond_with("kinematic", std::nullopt));
  // No frame yet: a script's start, or a game that starts paused, asks now (the waves at 0 seconds).
  const float waves = water_heave(engine->scene_desc().materials[0].water, 1.0f, -2.0f, 0.0).height;
  CHECK(std::stof(ruby(*engine, "Water.height_at(1, -2)")) == doctest::Approx(waves));
  CHECK(ruby(*engine, "Water.under?(Vector3.new(0, -1, 0))") == "true");
}
