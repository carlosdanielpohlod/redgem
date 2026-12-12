// Scatter, as scripts use it: copies of an object's mesh put on the ground of a running game.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include <mruby.h>
#include <mruby/string.h>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "scene/ground/splat_map.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"
#include "scene/shapes/terrain.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr float kGroundHeight = 2.0f;  // meters: where the ground lies
constexpr float kGroundScale = 4.0f;   // of the 10 m plane: from -20 to 20 m
constexpr int kGroundMesh = 0;
constexpr int kTuftMesh = 1;
constexpr std::size_t kTuftNode = 2;
constexpr float kTolerance = 1e-3f;
constexpr const char* kOnTheGround =
    "Scatter.place('Tuft', count: 300, area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], ground: Scene.find('Ground'), "
    "seed: 3, scale: 0.5..1.5)";
// Half of this area is beyond the ground's edge.
constexpr const char* kHalfOff =
    "Scatter.place('Tuft', count: 300, area: [Vector3[0, 0, -10], Vector3[40, 0, 10]], ground: Scene.find('Ground'), "
    "seed: 3)";
constexpr std::size_t kAsked = 300;

// A camera, a ground with a collider, a tuft to scatter (a template, hidden in the game) and an
// object without a mesh.
SceneDesc meadow() {
  SceneDesc desc;
  desc.meshes = {MeshDesc{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}},
                 MeshDesc{"Tuft", {make_primitive(PrimitiveShape::Cube)}, {}, {}, {}}};
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = kGroundMesh;
  ground.local.position = {0.0f, kGroundHeight, 0.0f};
  ground.local.scale = Vec3::one() * kGroundScale;
  ground.props = {{props::kCollider, std::string(props::kColliderMesh)}};
  NodeDesc tuft;
  tuft.name = "Tuft";
  tuft.mesh = kTuftMesh;
  tuft.props = {{props::kPrefab, true}};
  NodeDesc empty;
  empty.name = "Empty";
  desc.nodes = {camera, ground, tuft, empty};
  return desc;
}

constexpr std::size_t kGroundNode = 1;
constexpr int kSplatSize = 16;
constexpr int kGrass = 0;
constexpr int kRoad = 1;
constexpr float kBlendReach = 0.5f;  // meters: where two texels mix, around the road's edge at x = 0

// The meadow, its ground drawn with two layers: grass, and a road over its east half (x > 0).
SceneDesc meadow_with_road() {
  SceneDesc desc = meadow();
  MeshDesc& ground = desc.meshes[kGroundMesh];
  ground.bounds = mesh_bounds_of(ground.primitives.front());  // the map lies over the mesh's bounds
  TerrainLayers layers;
  layers.name = "meadow";
  layers.node = static_cast<int>(kGroundNode);
  for (const char* name : {"grass", "road"}) {
    TerrainLayer layer;
    layer.name = name;
    layers.layers.push_back(layer);
  }
  layers.splat = make_splat(kSplatSize, kGrass);
  LayerWeights road{};
  road[kRoad] = 1.0f;
  for (int row = 0; row < kSplatSize; ++row) {
    for (int column = kSplatSize / 2; column < kSplatSize; ++column) set_texel(layers.splat, column, row, road);
  }
  desc.nodes[kGroundNode].props[props::kTerrainLayers] = std::string("meadow");
  desc.terrains = {layers};
  return desc;
}

// The meadow with every texel of its map the same mix of grass and road.
SceneDesc meadow_mixed_with_road(float road_share) {
  SceneDesc desc = meadow_with_road();
  LayerWeights mix{};
  mix[kGrass] = 1.0f - road_share;
  mix[kRoad] = road_share;
  for (int row = 0; row < kSplatSize; ++row) {
    for (int column = 0; column < kSplatSize; ++column) set_texel(desc.terrains.front().splat, column, row, mix);
  }
  return desc;
}

std::unique_ptr<Engine> engine_for(const SceneDesc& scene) {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.scene = &scene;
  options.save_file = redgem::test::temp_root() / "redgem-scatter-test" / "save.json";  // never written
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto engine = std::move(std::get<std::unique_ptr<Engine>>(created));
  engine->frame(config::kDefaultFixedDeltaSeconds);
  return engine;
}

std::string ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  mrb_state* mrb = engine.scripts().vm().state();
  return RSTRING_PTR(mrb_obj_as_string(mrb, result.value));
}

bool fails(Engine& engine, const std::string& code) { return !engine.scripts().eval(code, "bad.rb").ok; }

const std::vector<Transform>& places(Engine& engine, std::size_t set) {
  return engine.scene().scattered().sets().at(set).places;
}

}  // namespace

TEST_CASE("Scatter.place puts copies of an object's mesh on the ground, and says how many") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, std::string("$meadow = ") + kOnTheGround + "; $meadow.count") == std::to_string(kAsked));
  REQUIRE(engine->scene().scattered().sets().size() == 1);
  const ScatterSet& set = engine->scene().scattered().sets().front();
  CHECK(set.mesh == kTuftMesh);
  CHECK(set.places.size() == kAsked);
  for (const Transform& place : set.places) {
    CHECK(place.position.y == doctest::Approx(kGroundHeight).epsilon(kTolerance));
    CHECK(place.scale.x >= 0.5f);
    CHECK(place.scale.x <= 1.5f);
  }
  CHECK(engine->scene().at(static_cast<ObjectId>(kTuftNode)).prefab);  // the template stays a template
}

TEST_CASE("a mirrored template makes a mirrored set, which is drawn the right way out") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine, kOnTheGround);
  ruby(*engine, "Scene.find('Tuft').transform.scale = Vector3.new(-1, 1, 1)");
  ruby(*engine, kOnTheGround);
  REQUIRE(engine->scene().scattered().sets().size() == 2);
  CHECK_FALSE(engine->scene().scattered().sets()[0].mirrored);
  CHECK(engine->scene().scattered().sets()[1].mirrored);
  CHECK(places(*engine, 1).front().scale.x < 0.0f);
}

TEST_CASE("the same seed scatters the same copies; where the ground ends none are put") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine, kOnTheGround);
  ruby(*engine, kOnTheGround);
  REQUIRE(engine->scene().scattered().sets().size() == 2);
  for (std::size_t i = 0; i < kAsked; ++i) CHECK(places(*engine, 0)[i].position.x == places(*engine, 1)[i].position.x);
  const std::string placed = ruby(*engine, std::string(kHalfOff) + ".count");
  CHECK(std::stoul(placed) < kAsked);
  CHECK(std::stoul(placed) > 0);
  for (const Transform& place : places(*engine, 2)) CHECK(place.position.x <= kGroundScale * 5.0f);
}

TEST_CASE("scattered copies are taken away by their set, or all at once") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, std::string("first = ") + kOnTheGround + "; " + kOnTheGround + "; first.remove") == "true");
  CHECK(engine->scene().scattered().sets().size() == 1);
  CHECK(ruby(*engine, "Scatter.clear; 'cleared'") == "cleared");
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("Scatter.place refuses what it cannot scatter, and numbers out of their range") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(fails(*engine, "Scatter.place('Nobody', count: 1, area: [Vector3.zero, Vector3.one])"));
  CHECK(fails(*engine, "Scatter.place('Empty', count: 1, area: [Vector3.zero, Vector3.one])"));
  CHECK(fails(*engine, "Scatter.place('Tuft', count: 0, area: [Vector3.zero, Vector3.one])"));
  CHECK(fails(*engine, "Scatter.place('Tuft', count: 1, area: [Vector3.zero, Vector3.one], scale: 2.0..1.0)"));
  CHECK(fails(*engine, "Scatter.place('Tuft', count: 1, area: [Vector3.zero, Vector3.one], seed: -1)"));
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("without a ground, copies stand on the bottom of their area") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine, "Scatter.place('Tuft', count: 10, area: [Vector3[-1, 5, -1], Vector3[1, 9, 1]])");
  for (const Transform& place : places(*engine, 0)) CHECK(place.position.y == 5.0f);
}

TEST_CASE("Scatter.place shares placements and appearance with its lighter distance meshes") {
  constexpr float kReplacementDistance = 30.0f;  // meters before the ground mesh takes over
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine,
             "$lods = Scatter.place('Tuft', count: 10, area: [Vector3.zero, Vector3.one], "
             "fade: 4.0, lods: [['Ground', 30.0]]); $lods.count") == "10");
  const auto& sets = engine->scene().scattered().sets();
  REQUIRE(sets.size() == 1);
  REQUIRE(sets.front().lods.size() == 1);
  CHECK(sets.front().lods.front().mesh == kGroundMesh);
  CHECK(sets.front().lods.front().from == kReplacementDistance);
  CHECK(sets.front().places.size() == 10);
  CHECK(engine->scene().scattered().copies() == 10);
  CHECK(ruby(*engine, "$lods.remove") == "true");
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("Scatter.place rejects invalid LOD chains without adding partial sets") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string call = "Scatter.place('Tuft', count: 1, area: [Vector3.zero, Vector3.one], fade: 4.0, lods: ";
  for (const char* lods :
       {"false", "[false]", "[['Ground']]", "[['Nobody', 30.0]]", "[['Empty', 30.0]]", "[['Ground', -1.0]]",
        "[['Ground', 1e100]]", "[['Ground', 0.0]]", "[['Ground', 30.0], ['Tuft', 32.0]]",
        "[['Ground', 30.0], ['Tuft', 20.0]]", "[['Ground', 10.0], ['Tuft', 20.0], ['Ground', 30.0], ['Tuft', 40.0]]"}) {
    CHECK_MESSAGE(fails(*engine, call + lods + ")"), lods);
    CHECK(engine->scene().scattered().sets().empty());
  }
}

TEST_CASE("a replacement waits out the fade-in of the level before it, which the camera's own level has none of") {
  SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string call = "Scatter.place('Tuft', count: 1, area: [Vector3.zero, Vector3.one], fade: 4.0, lods: ";
  CHECK(ruby(*engine, call + "[['Ground', 3.0], ['Tuft', 7.5]]).count") == "1");  // nearer than the fade: fine
  CHECK(fails(*engine, call + "[['Ground', 3.0], ['Tuft', 7.0]])"));              // the second within it
  constexpr double kDrawnFrom = 10.0;  // a base level that fades in from here
  scene.nodes[kTuftNode].props["visible_from"] = kDrawnFrom;
  auto far = engine_for(scene);
  CHECK(fails(*far, call + "[['Ground', 13.0]])"));
  CHECK(ruby(*far, call + "[['Ground', 14.5]]).count") == "1");
}

TEST_CASE("Scatter.place keeps all LOD transitions inside the base drawing range") {
  SceneDesc scene = meadow();
  constexpr double kEndDistance = 32.0;  // the end must leave room for the whole transition
  scene.nodes[kTuftNode].props["visible_to"] = kEndDistance;
  auto engine = engine_for(scene);
  CHECK(fails(*engine,
              "Scatter.place('Tuft', count: 1, area: [Vector3.zero, Vector3.one], "
              "fade: 4.0, lods: [['Ground', 30.0]])"));
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("Scatter.place on a layer puts copies only where that layer takes enough of the ground") {
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  const std::string area = "area: [Vector3[-15, 0, -15], Vector3[15, 0, 15]], ground: Scene.find('Ground'), seed: 4";
  const std::size_t grass =
      std::stoul(ruby(*engine, "Scatter.place('Tuft', count: 400, " + area + ", layer: 'grass').count"));
  const std::size_t road =
      std::stoul(ruby(*engine, "Scatter.place('Tuft', count: 400, " + area + ", layer: :road).count"));
  REQUIRE(grass > 0);
  REQUIRE(road > 0);
  for (const Transform& place : places(*engine, 0)) CHECK(place.position.x < kBlendReach);
  for (const Transform& place : places(*engine, 1)) CHECK(place.position.x > -kBlendReach);
  const std::size_t all = std::stoul(ruby(*engine, "Scatter.place('Tuft', count: 400, " + area + ").count"));
  CHECK(grass + road <= all + all / 10);  // the halves, give or take where they mix
  CHECK(grass < all);
}

TEST_CASE("Scatter.place on a layer keeps the copies where the layer takes at least least: of the spot") {
  constexpr float kRoadShare = 0.3f;  // of every spot: past least: 0.2, short of the usual 0.5
  const SceneDesc scene = meadow_mixed_with_road(kRoadShare);
  auto engine = engine_for(scene);
  const std::string call =
      "Scatter.place('Tuft', count: 50, area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], "
      "ground: Scene.find('Ground'), layer: 'road'";
  CHECK(ruby(*engine, call + ", least: 0.2).count") == "50");
  CHECK(ruby(*engine, call + ").count") == "0");
  CHECK(ruby(*engine, call + ", least: 0.5).count") == "0");
}

TEST_CASE("Scatter.place refuses a layer it cannot find, a ground without layers, and a bad least:") {
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  const std::string call = "Scatter.place('Tuft', count: 1, area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ";
  CHECK(fails(*engine, call + "ground: Scene.find('Ground'), layer: 'sand')"));
  CHECK(fails(*engine, call + "layer: 'grass')"));
  CHECK(fails(*engine, call + "ground: Scene.find('Tuft'), layer: 'grass')"));
  CHECK(fails(*engine, call + "ground: Scene.find('Ground'), layer: 'grass', least: 1.5)"));
  CHECK(fails(*engine, call + "ground: Scene.find('Ground'), least: 0.5)"));  // least: without a layer:
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("Scatter.place's cover_from: ends the copies there and hands over to their ground layer") {
  constexpr float kCoverFrom = 30.0f;
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  ruby(*engine,
       "Scatter.place('Tuft', count: 50, area: [Vector3[-10, 0, -10], Vector3[0, 0, 10]], "
       "ground: Scene.find('Ground'), layer: 'grass', fade: 4.0, cover_from: 30.0)");
  const auto& sets = engine->scene().scattered().sets();
  REQUIRE(sets.size() == 1);
  CHECK(sets.front().visible_to == doctest::Approx(kCoverFrom));
  CHECK(sets.front().cover_node == static_cast<int>(kGroundNode));
  CHECK(sets.front().cover_layer == kGrass);
}

TEST_CASE("Scatter.place without cover_from: hands over to no layer") {
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  ruby(*engine,
       "Scatter.place('Tuft', count: 5, area: [Vector3[-10, 0, -10], Vector3[0, 0, 10]], "
       "ground: Scene.find('Ground'), layer: 'grass')");
  REQUIRE(engine->scene().scattered().sets().size() == 1);
  CHECK(engine->scene().scattered().sets().front().cover_node == kNoIndex);
}

TEST_CASE("Scatter.place refuses cover_from: without a layer, too near, or short of its LODs") {
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  const std::string call =
      "Scatter.place('Tuft', count: 1, area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground'), ";
  CHECK(fails(*engine, call + "cover_from: 30.0)"));
  CHECK(fails(*engine, call + "layer: 'grass', fade: 4.0, cover_from: 2.0)"));
  CHECK(fails(*engine, call + "layer: 'grass', cover_from: 0.0)"));
  CHECK(fails(*engine, call + "layer: 'grass', fade: 4.0, cover_from: 30.0, lods: [['Ground', 28.0]])"));
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("Scatter.place's impostor_from: draws the copies as impostors past there") {
  constexpr float kImpostorFrom = 120.0f;
  constexpr int kSmallAtlas = 512;
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  ruby(*engine,
       "Scatter.place('Tuft', count: 5, area: [Vector3[-10, 0, -10], Vector3[0, 0, 10]], "
       "ground: Scene.find('Ground'), fade: 4.0, impostor_from: 120.0, impostor_atlas: 512)");
  const auto& sets = engine->scene().scattered().sets();
  REQUIRE(sets.size() == 1);
  CHECK(sets.front().impostor.on());
  CHECK(sets.front().impostor.from == doctest::Approx(kImpostorFrom));
  CHECK(sets.front().impostor.atlas == kSmallAtlas);
  CHECK(sets.front().impostor.views == kDefaultImpostorViews);  // (512 / 12 pixels a picture: enough)
}

TEST_CASE("Scatter.place's impostor_views: sets the pictures along each side, fewer for a small atlas") {
  constexpr int kViews = 16;
  constexpr int kSmallestAtlasViews = kSmallestImpostorAtlas / kSmallestImpostorView;
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  const std::string call = "Scatter.place('Tuft', count: 5, area: [Vector3[-10, 0, -10], Vector3[0, 0, 10]], ";
  ruby(*engine, call + "impostor_from: 120.0, impostor_views: 16)");
  ruby(*engine, call + "impostor_from: 120.0, impostor_atlas: 256)");
  const auto& sets = engine->scene().scattered().sets();
  REQUIRE(sets.size() == 2);
  CHECK(sets.front().impostor.views == kViews);
  CHECK(sets.front().impostor.atlas == kDefaultImpostorAtlas);
  CHECK(sets.back().impostor.views == kSmallestAtlasViews);
}

TEST_CASE("Scatter.place without impostor_from: draws no impostor") {
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  ruby(*engine, "Scatter.place('Tuft', count: 5, area: [Vector3[-10, 0, -10], Vector3[0, 0, 10]])");
  REQUIRE(engine->scene().scattered().sets().size() == 1);
  CHECK_FALSE(engine->scene().scattered().sets().front().impostor.on());
}

TEST_CASE("Scatter.place refuses an impostor before its last level fades in, past its end, or an odd atlas or grid") {
  const SceneDesc scene = meadow_with_road();
  auto engine = engine_for(scene);
  const std::string call = "Scatter.place('Tuft', count: 1, area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ";
  CHECK(fails(*engine, call + "impostor_from: 0.0)"));
  CHECK(fails(*engine, call + "fade: 4.0, lods: [['Ground', 30.0]], impostor_from: 32.0)"));
  CHECK(
      fails(*engine,
            call + "ground: Scene.find('Ground'), layer: 'grass', fade: 4.0, cover_from: 30.0, impostor_from: 28.0)"));
  CHECK(fails(*engine, call + "impostor_from: 50.0, impostor_atlas: 1000)"));
  CHECK(fails(*engine, call + "impostor_from: 50.0, impostor_atlas: 8192)"));
  CHECK(fails(*engine, call + "impostor_from: 50.0, impostor_views: 3)"));
  CHECK(fails(*engine, call + "impostor_from: 50.0, impostor_views: 33)"));
  CHECK(fails(*engine, call + "impostor_from: 50.0, impostor_atlas: 512, impostor_views: 32)"));
  CHECK(engine->scene().scattered().sets().empty());
}

namespace {

constexpr float kTreeSpacing = 2.5f;     // meters between trunks, as the calls below ask
constexpr float kRaySlack = 1e-3f;       // meters a ray to the ground may land off the spot it was cast over
constexpr std::size_t kTreeTries = 400;  // as the calls below ask: more than the area has room for
// Firs crowd the west half; birches go all over, in the room the firs leave.
constexpr const char* kFirs =
    "$firs = Scatter.place('Tuft', count: 400, area: [Vector3[-10, 0, -10], Vector3[0, 0, 10]], "
    "ground: Scene.find('Ground'), seed: 3, spacing: 2.5)";
constexpr const char* kBirches =
    "$birches = Scatter.place('Tuft', count: 400, area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], "
    "ground: Scene.find('Ground'), seed: 4, spacing: 2.5, apart_from: [$firs], clumps: {size: 6, share: 0.6})";

float ground_gap(const Transform& a, const Transform& b) {
  return std::hypot(a.position.x - b.position.x, a.position.z - b.position.z);
}

// The least distance on the ground between any two copies of the scene's sets.
float nearest_copies(Engine& engine) {
  std::vector<Transform> all;
  for (const ScatterSet& set : engine.scene().scattered().sets())
    all.insert(all.end(), set.places.begin(), set.places.end());
  float nearest = std::numeric_limits<float>::infinity();
  for (std::size_t i = 0; i < all.size(); ++i) {
    for (std::size_t j = i + 1; j < all.size(); ++j) nearest = std::min(nearest, ground_gap(all[i], all[j]));
  }
  return nearest;
}

}  // namespace

TEST_CASE("Scatter.place's spacing: and apart_from: keep two sets' copies apart, the same for the same seed") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(std::stoul(ruby(*engine, std::string(kFirs) + "; $firs.count")) < kTreeTries);
  CHECK(std::stoul(ruby(*engine, std::string(kBirches) + "; $birches.count")) > 0);
  CHECK(nearest_copies(*engine) >= kTreeSpacing - kRaySlack);
  ruby(*engine, kBirches);
  REQUIRE(engine->scene().scattered().sets().size() == 3);
  CHECK(places(*engine, 1).size() == places(*engine, 2).size());
  for (std::size_t i = 0; i < places(*engine, 1).size(); ++i)
    CHECK(places(*engine, 1)[i].position.x == places(*engine, 2)[i].position.x);
}

TEST_CASE("Scatter.place refuses apart_from: without spacing:, a set removed or not a set, and bad numbers") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine, std::string(kFirs) + "; $gone = $firs; " + kFirs + "; $gone.remove");
  const std::string call = "Scatter.place('Tuft', count: 1, area: [Vector3.zero, Vector3.one], ";
  CHECK(fails(*engine, call + "apart_from: [$firs])"));
  CHECK(fails(*engine, call + "spacing: 1.0, apart_from: [$gone])"));
  CHECK(fails(*engine, call + "spacing: 1.0, apart_from: ['Tuft'])"));
  CHECK(fails(*engine, call + "spacing: 1.0, apart_from: $firs)"));
  CHECK(fails(*engine, call + "spacing: 0.0)"));
  CHECK(fails(*engine, call + "spacing: 0.001)"));  // under a centimeter: rounds toward no spacing
  CHECK(fails(*engine, call + "clumps: {size: 0, share: 0.5})"));
  CHECK(fails(*engine, call + "clumps: {size: 5, share: 0.0})"));
  CHECK(fails(*engine, call + "clumps: {size: 5, share: 1.5})"));
  CHECK(fails(*engine, call + "clumps: {size: 5})"));
  CHECK(engine->scene().scattered().sets().size() == 1);
  CHECK(ruby(*engine, call + "apart_from: []).count") == "1");  // an empty list asks for nothing
}

TEST_CASE("a set kept from another scene is never taken for one of this scene's") {
  Scattered one;
  Scattered another;
  CHECK(one.add(ScatterSet{}) != another.add(ScatterSet{}));
}
