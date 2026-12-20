// River.new and Waterfall.new, as scripts use them: flowing water added to a running game, its
// surface found by the Water module, and taken away again.

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include <mruby.h>
#include <mruby/string.h>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "scene/flowing_water.hpp"
#include "scene/shapes/primitives.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr const char* kRiver =
    "$river = River.new(points: [Vector3[0, 10, 0], Vector3[0, 10, 10], [0, 6, 14], Vector3[0, 6, 24]], "
    "width: 4.0, speed: 1.5, color: [30, 60, 55], absorption: [0.5, 0.1, 0.08])";
constexpr const char* kFall = "$fall = Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0)";
constexpr int kStepFrames = 3;

std::unique_ptr<Engine> engine_for(const SceneDesc& scene) {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.scene = &scene;
  options.save_file = redgem::test::temp_root() / "redgem-river-test" / "save.json";  // never written
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto engine = std::move(std::get<std::unique_ptr<Engine>>(created));
  engine->frame(config::kDefaultFixedDeltaSeconds);
  return engine;
}

// A scene with only a camera: no water until a script adds some.
SceneDesc dry_scene() {
  SceneDesc desc;
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  desc.nodes = {camera};
  return desc;
}

constexpr float kPondX = 50.0f;  // meters east of the river and the falls: a still pond of its own
constexpr std::size_t kPositionChannels = 3;

// A meter-wide still pond at height 0, far off: the scene has water before any script adds some.
// A calm pond (its waves would move the heights asked of it).
SceneDesc pond_scene() {
  SceneDesc desc = dry_scene();
  MaterialDesc water;
  water.water.enabled = true;
  water.water.wave_height = 0.0f;
  desc.materials = {water};
  MeshDesc plane;
  plane.primitives = {make_primitive(PrimitiveShape::Plane)};
  plane.primitives[0].material = 0;
  const auto& positions = plane.primitives[0].positions;
  for (std::size_t i = 0; i < positions.size(); i += kPositionChannels) plane.bounds.include(vec3_from(&positions[i]));
  desc.meshes = {plane};
  NodeDesc pond;
  pond.name = "Pond";
  pond.mesh = 0;
  pond.local.position = {kPondX, 0.0f, 0.0f};
  desc.nodes.push_back(pond);
  return desc;
}

std::string ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  mrb_state* mrb = engine.scripts().vm().state();
  return RSTRING_PTR(mrb_obj_as_string(mrb, result.value));
}

bool fails(Engine& engine, const std::string& code) { return !engine.scripts().eval(code, "bad.rb").ok; }

void step(Engine& engine) {
  for (int frame = 0; frame < kStepFrames; ++frame) engine.frame(config::kDefaultFixedDeltaSeconds);
}

}  // namespace

TEST_CASE("River.new adds flowing water to the running scene: an object at its first point, its mesh and material") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  ruby(*engine, kRiver);
  CHECK(ruby(*engine, "$river.object.name") == "River");
  CHECK(ruby(*engine, "$river.object.transform.position.y") == "10.0");
  const MaterialDesc& material = engine->scene_desc().materials.back();
  CHECK(material.water.enabled);
  CHECK(material.water.flow == WaterFlow::River);
  CHECK(material.water.absorption.x == doctest::Approx(0.5f));
  CHECK(material.base_color.g < 0.1f);  // (60 of 255, in linear light)
  const MeshDesc& mesh = engine->scene_desc().meshes.back();
  REQUIRE(mesh.primitives.size() == 1);
  CHECK_FALSE(mesh.primitives.front().texcoords1.empty());
}

TEST_CASE("a river is water the Water module finds, down its slope, from the next steps on") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, "Water.height_at(0, 5).inspect") == "nil");
  ruby(*engine, kRiver);
  step(*engine);
  CHECK(ruby(*engine, "Water.height_at(0, 5).round(2)") == "10.0");
  CHECK(ruby(*engine, "Water.height_at(0, 20).round(2)") == "6.0");
  CHECK(ruby(*engine, "Water.under?(Vector3[0, 5, 20])") == "true");
}

TEST_CASE("a river's and a basin's water is found the moment they are made, in a scene with water already") {
  const SceneDesc scene = pond_scene();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, "Water.height_at(50, 0).round(2)") == "0.0");
  ruby(*engine, kRiver);
  CHECK(ruby(*engine, "Water.height_at(0, 5).round(2)") == "10.0");  // no step in between
  CHECK(ruby(*engine, "Water.depth_at(Vector3[0, 5, 20]).round(2)") == "1.0");
  CHECK(ruby(*engine, "Water.under?(Vector3[0, 5, 20])") == "true");
  ruby(*engine, "$fall = Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, basin: 4.0)");
  CHECK(ruby(*engine, "Water.height_at(10, 3).round(2)") == "1.97");  // (just under the foot: kBasinSink)
  CHECK(ruby(*engine, "Water.under?(Vector3[10, 1.5, 3])") == "true");
  CHECK(ruby(*engine, "Water.height_at(50, 0).round(2)") == "0.0");  // the pond is still there
}

TEST_CASE("a copy of a pond is water the moment it is spawned") {
  const SceneDesc scene = pond_scene();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, "Water.height_at(0, 0).inspect") == "nil");
  ruby(*engine, "Scene.spawn('Pond', position: Vector3[0, 3, 0])");
  CHECK(ruby(*engine, "Water.height_at(0, 0).round(2)") == "3.0");
}

TEST_CASE("a second river is found at once, before any step") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  ruby(*engine, kRiver);
  ruby(*engine, "River.new(points: [Vector3[30, 4, 0], Vector3[30, 4, 10]], width: 3.0)");
  CHECK(ruby(*engine, "Water.height_at(30, 5).round(2)") == "4.0");
  CHECK(ruby(*engine, "Water.height_at(0, 5).round(2)") == "10.0");
}

TEST_CASE("Waterfall.new adds a sheet and a foam pool that are not water to stand in, and mist") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  const std::size_t materials = engine->scene_desc().materials.size();
  ruby(*engine, kFall);
  REQUIRE(engine->scene_desc().materials.size() == materials + 2);
  CHECK(engine->scene_desc().materials[materials].water.flow == WaterFlow::Fall);
  CHECK(engine->scene_desc().materials[materials + 1].water.flow == WaterFlow::Pool);
  CHECK(engine->scene_desc().meshes.back().primitives.size() == 2);
  step(*engine);
  CHECK(ruby(*engine, "Water.height_at(10, 1).inspect") == "nil");
  CHECK(ruby(*engine, "$fall.instance_variable_get(:@emitters).size") == "9");  // mist, 3 x (spray, churn), 2 drops
  CHECK(ruby(*engine, "Waterfall.away_from_lip([Vector3[0, 5, 0], Vector3[0, 3, 0], Vector3[0, 0, 2]]).z.round(2)") ==
        "1.0");  // past a point straight under the lip
}

TEST_CASE("Waterfall.new with a basin: calm water at its foot, to stand in") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  ruby(*engine, "$fall = Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, basin: 4.0)");
  CHECK(engine->scene_desc().materials.back().water.flow == WaterFlow::Basin);
  CHECK(engine->scene_desc().meshes.back().primitives.size() == 3);
  step(*engine);
  CHECK(ruby(*engine, "Water.height_at(10, 3).round(2)") == "1.97");
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, basin: -1)"));
}

TEST_CASE(
    "a waterfall's basin landing in a river made before it takes the river's look, so the two meet with no seam") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  ruby(*engine, kRiver);
  const MaterialDesc river = engine->scene_desc().materials.back();
  const char* into =
      "Waterfall.new(points: [Vector3[0, 13, -6], Vector3[0, 10, -2]], width: 2.0, basin: 3.0, "
      "color: [200, 220, 230])";  // its foot 2 m before the river's first point, level with it
  ruby(*engine, into);
  const std::vector<MaterialDesc>& materials = engine->scene_desc().materials;
  const MaterialDesc& basin = materials.back();
  CHECK(basin.base_color.r == doctest::Approx(river.base_color.r));
  CHECK(basin.base_color.g == doctest::Approx(river.base_color.g));
  CHECK(basin.water.absorption.x == doctest::Approx(river.water.absorption.x));
  CHECK(materials[materials.size() - 3].base_color.r > river.base_color.r);  // the sheet keeps its own color
  ruby(*engine,
       "Waterfall.new(points: [Vector3[40, 13, 0], Vector3[40, 4, 2]], width: 2.0, basin: 3.0, "
       "color: [200, 220, 230])");  // far from the river: its own look
  CHECK(engine->scene_desc().materials.back().base_color.r > river.base_color.r);
}

TEST_CASE("Waterfall.new takes how solid its sheet stays and how soon it whitens") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  const std::size_t materials = engine->scene_desc().materials.size();
  ruby(*engine,
       "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, density: 0.5, aeration: 2.5)");
  CHECK(engine->scene_desc().materials[materials].water.aeration == doctest::Approx(2.5f));
  ruby(*engine, "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0)");
  CHECK(engine->scene_desc().materials[materials + 2].water.aeration == doctest::Approx(kSheetAeration));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, density: 1.5)"));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, aeration: -1)"));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, aeration: 9)"));
}

TEST_CASE("Waterfall.new takes how far apart its ropes are, how long and how irregular") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  const std::size_t materials = engine->scene_desc().materials.size();
  ruby(*engine,
       "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, rope_spacing: 0.8, "
       "rope_length: 1.5, rope_irregularity: 0.6)");
  const SheetRopes& ropes = engine->scene_desc().materials[materials].water.ropes;
  CHECK(ropes.spacing == doctest::Approx(0.8f));
  CHECK(ropes.length == doctest::Approx(1.5f));
  CHECK(ropes.irregularity == doctest::Approx(0.6f));
  ruby(*engine, "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0)");
  const SheetRopes& usual = engine->scene_desc().materials[materials + 2].water.ropes;
  CHECK(usual.spacing == doctest::Approx(kSheetRopeSpacing));
  CHECK(usual.length == doctest::Approx(kSheetRopeLength));
  CHECK(usual.irregularity == doctest::Approx(0.0f));
  ruby(*engine, "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, rope_length: nil)");
  CHECK(engine->scene_desc().materials[materials + 4].water.ropes.length == doctest::Approx(kSheetRopeLength));
  const std::string fall = "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, ";
  CHECK(fails(*engine, fall + "rope_spacing: 0)"));
  CHECK(fails(*engine, fall + "rope_length: 50)"));
  CHECK(fails(*engine, fall + "rope_irregularity: 2)"));
  CHECK(fails(*engine, fall + "rope_length: \"long\")"));
}

TEST_CASE("Waterfall.new takes how far its spray wets the rock round it") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  const std::size_t materials = engine->scene_desc().materials.size();
  ruby(*engine, "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, wet: 4)");
  CHECK(engine->scene_desc().materials[materials].water.wet == doctest::Approx(4.0f));
  ruby(*engine, "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0, wet: 0)");
  CHECK(engine->scene_desc().materials[materials + 2].water.wet == doctest::Approx(0.0f));
  ruby(*engine, "Waterfall.new(points: [Vector3[10, 8, 0], Vector3[10, 2, 2]], width: 2.0)");
  CHECK(engine->scene_desc().materials[materials + 4].water.wet == doctest::Approx(kSheetWet));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, wet: -1)"));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, wet: 11)"));
}

TEST_CASE("Waterfall.new takes how opaque its mist is, from none to as usual") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  const std::string fall = "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, mist_opacity: ";
  CHECK_FALSE(fails(*engine, fall + "0.4)"));
  CHECK_FALSE(fails(*engine, fall + "0)"));
  CHECK(fails(*engine, fall + "1.5)"));
  CHECK(fails(*engine, fall + "-0.1)"));
  CHECK(fails(*engine, fall + "nil)"));
  CHECK(fails(*engine, fall + "5, mist: false)"));
}

TEST_CASE("a river and a waterfall are taken away once, with their mist") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  ruby(*engine, kRiver);
  ruby(*engine, kFall);
  CHECK(ruby(*engine, "$river.remove") == "true");
  CHECK(ruby(*engine, "$river.remove") == "false");
  CHECK(ruby(*engine, "$fall.remove") == "true");
  CHECK(ruby(*engine, "$fall.instance_variable_get(:@emitters).none?(&:active?)") == "true");
  step(*engine);
  CHECK(ruby(*engine, "Water.height_at(0, 5).inspect") == "nil");
}

TEST_CASE("River.new and Waterfall.new refuse paths, widths and looks out of their range") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0]], width: 2)"));
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0], Vector3[0, 0, 0]], width: 2)"));
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0], Vector3[0, 0, 5]], width: 0)"));
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0], Vector3[0, 0, 5]], width: [1, 2, 3])"));
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0], Vector3[0, 0, 5]], width: 2, speed: -1)"));
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0], Vector3[0, 0, 5]], width: 2, foam: 2)"));
  CHECK(fails(*engine, "River.new(points: [Vector3[0, 0, 0], Vector3[0, 0, 5]], width: 2, absorption: [1, 2])"));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 0, 0], Vector3[0, 3, 1]], width: 2)"));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, pool: -1)"));
  CHECK(fails(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 0]], width: 2)"));  // no way over
}

TEST_CASE("Waterfall.new takes a profile of steps its sheet hugs, and refuses steps that climb or are not steps") {
  const SceneDesc scene = dry_scene();
  auto engine = engine_for(scene);
  const std::string fall = "Waterfall.new(points: [Vector3[0, 9, 0], Vector3[0, 0, 2]], width: 2, profile: ";
  const std::size_t meshes = engine->scene_desc().meshes.size();
  ruby(*engine, fall + "[[0.3, 0.2], [2.9, 0.2, 3.0], [2.9, 1.2], [5.9, 1.2, 2.5]])");
  CHECK(engine->scene_desc().meshes.size() == meshes + 1);
  CHECK(fails(*engine, fall + "[[3, 0.2], [2, 0.2]])"));  // climbs
  CHECK(fails(*engine, fall + "[[12, 0.2]])"));           // under its foot
  CHECK(fails(*engine, fall + "[[1, 0.2, -1]])"));        // a width under none
  CHECK(fails(*engine, fall + "[[1]])"));                 // not a step
  CHECK(fails(*engine, fall + "3)"));
  CHECK(fails(*engine,
              "Waterfall.new(points: [Vector3[0, 9, 0], Vector3[0, 5, 1], Vector3[0, 0, 2]], width: 2, "
              "profile: [[1, 0.2]])"));  // a profile takes only the lip and the foot
}

namespace {

// A dry scene with one box collider: a cube scaled to `scale`, its middle at `position`.
SceneDesc box_scene(Vec3 position, Vec3 scale) {
  SceneDesc scene = dry_scene();
  MeshDesc cube;
  cube.primitives = {make_primitive(PrimitiveShape::Cube)};
  const auto& positions = cube.primitives[0].positions;
  for (std::size_t i = 0; i < positions.size(); i += kPositionChannels) cube.bounds.include(vec3_from(&positions[i]));
  scene.meshes = {cube};
  NodeDesc box;
  box.name = "Box";
  box.mesh = 0;
  box.local.position = position;
  box.local.scale = scale;
  box.props["collider"] = std::string("box");
  scene.nodes.push_back(box);
  return scene;
}

struct PoolFoam {
  std::vector<float> z;  // each vertex's, in the world
  std::vector<float> white;
};

// The foam of the pool of a waterfall from (0, 5, 0) to (0, 0, 1), made in `scene`.
PoolFoam pool_foam(const SceneDesc& scene) {
  auto engine = engine_for(scene);
  ruby(*engine, "Waterfall.new(points: [Vector3[0, 5, 0], Vector3[0, 0, 1]], width: 2, pool: 3, mist: false)");
  const PrimitiveDesc& pool = engine->scene_desc().meshes.back().primitives.back();
  PoolFoam foam;
  for (std::size_t vertex = 0; vertex * kPositionChannels < pool.positions.size(); ++vertex) {
    foam.z.push_back(pool.positions[vertex * kPositionChannels + 2]);  // the lip, its origin, is at z = 0
    foam.white.push_back(pool.texcoords1[vertex * 2 + 1]);
  }
  return foam;
}

}  // namespace

TEST_CASE("Waterfall.new fades its foam pool out before the rock that stands in it, found by physics") {
  const PoolFoam foam = pool_foam(box_scene({0.0f, 2.0f, -2.0f}, {10.0f, 6.0f, 4.0f}));  // its face at z = 0
  float in_rock = 0.0f;
  float out_front = 0.0f;
  for (std::size_t vertex = 0; vertex < foam.z.size(); ++vertex) {
    if (foam.z[vertex] < 0.0f) in_rock = std::max(in_rock, foam.white[vertex]);
    if (foam.z[vertex] > 1.5f) out_front = std::max(out_front, foam.white[vertex]);
  }
  CHECK(in_rock == doctest::Approx(0.0f));
  CHECK(out_front > 0.3f);
}

TEST_CASE("Waterfall.new keeps all of its foam pool on the ground it lands on, even ground a little over its foot") {
  const PoolFoam open = pool_foam(dry_scene());
  const PoolFoam on_ground = pool_foam(box_scene({0.0f, -0.95f, 0.0f}, {20.0f, 2.0f, 20.0f}));  // top 5 cm up
  CHECK(on_ground.white == open.white);
}
