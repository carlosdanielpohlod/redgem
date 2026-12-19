// Decals through Ruby: placed at a raycast hit, kept up to a limit, refused when wrong, and kept by
// no machine that draws nothing.

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <utility>

#include "app/presenter.hpp"
#include "core/config.hpp"
#include "editor/document/scene_document.hpp"
#include "decal_meshes.hpp"
#include "integration/physics_game.hpp"
#include "scene/decals.hpp"
#include "scene/props.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

namespace {

constexpr float kFloorSide = 20.0f;
constexpr int kScreenWidth = 320;
constexpr int kScreenHeight = 240;
constexpr const char* kGame = R"({"title": "Marks"})";

// A camera and a floor (a mesh that collides) at y = 0.
SceneDesc floor_scene() {
  SceneDesc desc = scene_with({});
  desc.nodes.pop_back();  // the helper's ground has no mesh to mark
  desc.meshes = {test::floor_quad(kFloorSide)};
  NodeDesc floor = node("Floor", Vec3::zero(), Vec3::one(), solid());
  floor.mesh = 0;
  desc.nodes.push_back(floor);
  return desc;
}

// A drawn game of `scene`, or of the game folder's own scene.glb with none.
std::unique_ptr<Engine> drawn_engine(const TempGame& game, const SceneDesc* scene, Presenter* presenter) {
  EngineOptions options;
  options.game_dir = game.dir;
  options.fixed_step = true;
  options.scene = scene;
  options.save_file = game.dir / "save.json";
  options.presenter = presenter;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

const DecalSystem& decals_of(Engine& engine) { return *engine.script_context().decals; }

constexpr const char* kSlabFile = "prefabs/slab.glb";
constexpr const char* kTemplatesFile = "prefabs/templates.glb";
constexpr float kSlabSide = 6.0f;
constexpr float kSlabThickness = 0.5f;
constexpr float kSlabsApart = 20.0f;                        // along x: the placed slab at 0, the spawned ones beyond
constexpr float kSecondSpawnX = kSlabsApart + kSlabsApart;  // the spawned prefab, past the spawned template
constexpr float kShotHeight = 5.0f;                         // where shots start, straight above what they hit
constexpr float kShotReach = 20.0f;
constexpr double kDecalReach = 0.01;  // (relative: a hole's corners lie a few centimeters from its middle)

void save(SceneDocument& document) {
  std::string error;
  REQUIRE_MESSAGE(document.save(error), error);
}

// A box that collides, flattened into a slab: a prefab piece shot at.
int slab(SceneDocument& document, const std::string& name, int parent = kNoIndex) {
  const int node = document.add_primitive(PrimitiveShape::Cube, name, Color{1, 1, 1, 1}, parent);
  Transform local;
  local.scale = {kSlabSide, kSlabThickness, kSlabSide};
  document.set_local(node, local, false);
  document.set_prop(node, props::kCollider, std::string("box"), false);
  return node;
}

// prefabs/slab.glb: a slab. prefabs/templates.glb: a group of templates for Scene.spawn, a slab
// among them. And a scene with a camera, a slab placed from the first and the templates placed.
void prefab_game(const TempGame& game) {
  std::filesystem::create_directories(game.dir / config::kPrefabsDirName);
  auto piece = SceneDocument::create_empty(game.dir / kSlabFile);
  slab(piece, "Slab");
  save(piece);
  auto templates = SceneDocument::create_empty(game.dir / kTemplatesFile);
  const int group = templates.add_empty("Templates");
  templates.set_prop(slab(templates, "SlabTemplate", group), props::kPrefab, true, false);
  save(templates);
  auto scene = SceneDocument::create_empty(game.dir / config::kSceneFileName);
  scene.add_camera("Camera", 1.0f);
  scene.set_prop(scene.add_empty("PlacedSlab"), props::kPrefabFile, std::string(kSlabFile), false);
  scene.set_prop(scene.add_empty("PlacedTemplates"), props::kPrefabFile, std::string(kTemplatesFile), false);
  save(scene);
}

// Shoots straight down at `x` and marks where it lands; whether the mark fell on anything.
std::string shot_down_at(Engine& engine, float x) {
  return ruby(engine, "hit = Physics.raycast(Vector3.new(" + std::to_string(x) + ", " + std::to_string(kShotHeight) +
                          ", 0), Vector3.new(0, -1, 0), " + std::to_string(kShotReach) +
                          "); hit ? Decals.place(hit) : :missed");
}

// Spawns a copy of `what` (a template's name, or a prefab file with `prefab`) at `x` on the floor's
// level, kept as $piece.
void spawn_at(Engine& engine, const std::string& what, float x, bool prefab) {
  ruby(engine, std::string("$piece = Scene.") + (prefab ? "spawn_prefab" : "spawn") + "('" + what +
                   "', position: Vector3.new(" + std::to_string(x) + ", 0, 0))");
}

}  // namespace

TEST_CASE("Decals.place marks the surface a raycast hit, from the hit or its point and normal") {
  const TempGame game(kGame);
  const SceneDesc scene = floor_scene();
  NullPresenter presenter({kScreenWidth, kScreenHeight});
  auto engine = drawn_engine(game, &scene, &presenter);
  frames(*engine, 1);
  ruby(*engine, "$hit = Physics.raycast(Vector3.new(1, 5, 2), Vector3.new(0, -1, 0), 20)");
  REQUIRE(ruby(*engine, "$hit.nil?") == "false");
  CHECK(ruby(*engine, "Decals.place($hit)") == "true");
  CHECK(ruby(*engine,
             "Decals.place($hit[:point], $hit[:normal], size: 0.3, depth: 0.1, spin: 45, "
             "color: [120, 20, 20], alpha: 200, image: :bullet_hole)") == "true");
  CHECK(ruby(*engine, "Decals.count") == "2");
  const Decal& last = decals_of(*engine).decals().back();
  CHECK(last.image == "bullet_hole");
  CHECK(last.color.a == doctest::Approx(200.0f / 255.0f));
  CHECK(ruby(*engine, "Decals.place(Vector3.new(0, 50, 0), Vector3.new(0, 1, 0))") == "false");  // in the air
  CHECK(ruby(*engine, "Decals.count") == "2");
}

TEST_CASE("Decals.place with paint: true keeps a painted mark, lighter than its surface can be") {
  const TempGame game(kGame);
  const SceneDesc scene = floor_scene();
  NullPresenter presenter({kScreenWidth, kScreenHeight});
  auto engine = drawn_engine(game, &scene, &presenter);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Decals.place(Vector3.zero, Vector3.up, color: :white, paint: true)") == "true");
  const Decal& painted = decals_of(*engine).decals().back();
  CHECK(painted.paint);
  CHECK(painted.color.r == doctest::Approx(1.0f));
  CHECK(ruby(*engine, "Decals.place(Vector3.zero, Vector3.up)") == "true");
  CHECK_FALSE(decals_of(*engine).decals().back().paint);
}

TEST_CASE("Decals.limit keeps the newest marks, and Decals.clear takes them all") {
  const TempGame game(kGame);
  const SceneDesc scene = floor_scene();
  NullPresenter presenter({kScreenWidth, kScreenHeight});
  auto engine = drawn_engine(game, &scene, &presenter);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Decals.limit") == std::to_string(kDefaultDecalLimit));
  ruby(*engine, "Decals.limit = 3; 5.times { |i| Decals.place(Vector3.new(i, 0, 0), Vector3.up, alpha: i * 10) }");
  CHECK(ruby(*engine, "Decals.count") == "3");
  CHECK(decals_of(*engine).decals().front().color.a == doctest::Approx(20.0f / 255.0f));
  ruby(*engine, "Decals.clear");
  CHECK(ruby(*engine, "Decals.count") == "0");
  CHECK(error_of(*engine, "Decals.limit = 0").find("Decals.limit") != std::string::npos);
  CHECK(error_of(*engine, "Decals.limit = 5000").find("Decals.limit") != std::string::npos);
}

TEST_CASE("Decals.place refuses a zero normal, a size or depth that is not a positive number, and a bad color") {
  const TempGame game(kGame);
  const SceneDesc scene = floor_scene();
  NullPresenter presenter({kScreenWidth, kScreenHeight});
  auto engine = drawn_engine(game, &scene, &presenter);
  frames(*engine, 1);
  CHECK(error_of(*engine, "Decals.place(Vector3.zero, Vector3.zero)").find("normal") != std::string::npos);
  for (const char* wrong : {"size: 0", "size: -1", "size: 1000", "depth: 0", "alpha: 300", "color: :plaid",
                            "color: [200, 0]", "color: [255, 0, 0, 100]", "spin: Float::NAN"}) {
    CAPTURE(wrong);
    CHECK_FALSE(error_of(*engine, std::string("Decals.place(Vector3.zero, Vector3.up, ") + wrong + ")").empty());
  }
  CHECK(error_of(*engine, "Decals.place({ point: Vector3.zero, normal: Vector3.up }, Vector3.up)").find("normal") !=
        std::string::npos);
  CHECK(error_of(*engine, "Decals.limit = 2.9").find("whole") != std::string::npos);
  CHECK(ruby(*engine, "Decals.count") == "0");
}

TEST_CASE("a machine that draws nothing keeps no decals") {
  const TempGame game(kGame);
  const SceneDesc scene = floor_scene();
  auto engine = engine_for(game, scene);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Decals.place(Vector3.zero, Vector3.up)") == "false");
  CHECK(ruby(*engine, "Decals.count") == "0");
}

TEST_CASE("a bullet hole lands on a piece placed from a prefab, on a spawned template and on a spawned prefab") {
  const TempGame game(kGame);
  prefab_game(game);
  NullPresenter presenter({kScreenWidth, kScreenHeight});
  auto engine = drawn_engine(game, nullptr, &presenter);
  frames(*engine, 1);
  CHECK(shot_down_at(*engine, 0.0f) == "true");
  spawn_at(*engine, "SlabTemplate", kSlabsApart, false);
  spawn_at(*engine, "slab.glb", kSecondSpawnX, true);
  frames(*engine, 1);
  CHECK(shot_down_at(*engine, kSlabsApart) == "true");
  CHECK(shot_down_at(*engine, kSecondSpawnX) == "true");
  constexpr int kHoles = 3;  // one on each piece
  CHECK(ruby(*engine, "Decals.count") == std::to_string(kHoles));
}

TEST_CASE("a bullet hole on a spawned prefab piece goes with it as it moves") {
  constexpr float kMovedBy = 5.0f;
  const TempGame game(kGame);
  prefab_game(game);
  NullPresenter presenter({kScreenWidth, kScreenHeight});
  auto engine = drawn_engine(game, nullptr, &presenter);
  spawn_at(*engine, "slab.glb", kSlabsApart, true);
  frames(*engine, 1);
  REQUIRE(shot_down_at(*engine, kSlabsApart) == "true");
  const DecalPiece mark = decals_of(*engine).decals().back().pieces.front();
  const ObjectId host = engine->scene().resolve(mark.host);
  REQUIRE(host != kNoObject);
  const std::vector<DecalCorner> before = world_corners(mark, engine->scene().world_transform(host));
  ruby(*engine, "$piece.transform.position = Vector3.new(" + std::to_string(kSlabsApart + kMovedBy) + ", 0, 0)");
  frames(*engine, 1);
  const std::vector<DecalCorner> after = world_corners(mark, engine->scene().world_transform(host));
  REQUIRE(after.size() == before.size());
  REQUIRE_FALSE(after.empty());
  CHECK(after.front().position.x - before.front().position.x == doctest::Approx(kMovedBy).epsilon(kDecalReach));
  CHECK(after.front().position.z == doctest::Approx(before.front().position.z));
  CHECK(decals_of(*engine).decals().back().pieces.front().host == mark.host);  // still on the piece
}
