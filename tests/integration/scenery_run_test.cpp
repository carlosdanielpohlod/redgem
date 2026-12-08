// A scene script's scenery (SceneScript#scenery): laid without the game for the editor
// (app/scenery_run.hpp), and before setup in the game.

#include <doctest/doctest.h>

#include <mruby.h>
#include <mruby/string.h>

#include <filesystem>
#include <string>
#include <variant>

#include "app/engine.hpp"
#include "app/scenery_run.hpp"
#include "core/config.hpp"
#include "core/files.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"
#include "temp_dirs.hpp"

using namespace redgem;

namespace {

constexpr float kGroundScale = 4.0f;  // of the 10 m plane: from -20 to 20 m
constexpr int kGroundMesh = 0;
constexpr int kTuftMesh = 1;
constexpr std::size_t kSceneryCopies = 300;  // what the scripts below ask for
constexpr std::size_t kSetupCopies = 50;
constexpr std::size_t kOneSet = 1;
constexpr std::size_t kBothSets = 2;
constexpr std::size_t kOneScript = 1;
constexpr const char* kPlace =
    "Scatter.place('Tuft', count: 300, area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], ground: find!('Ground'), "
    "seed: 3)\n";
constexpr const char* kSetup =
    "  def setup\n    ($order ||= []) << :setup\n    Scatter.place('Tuft', count: 50, area: [Vector3[-5, 0, -5], "
    "Vector3[5, 0, 5]], seed: 4)\n  end\n";

// A ground with a collider and a tuft to scatter (a template).
SceneDesc meadow() {
  SceneDesc desc;
  desc.meshes = {MeshDesc{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}},
                 MeshDesc{"Tuft", {make_primitive(PrimitiveShape::Cube)}, {}, {}, {}}};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = kGroundMesh;
  ground.local.scale = Vec3::one() * kGroundScale;
  ground.props = {{props::kCollider, std::string(props::kColliderMesh)}};
  NodeDesc tuft;
  tuft.name = "Tuft";
  tuft.mesh = kTuftMesh;
  tuft.props = {{props::kPrefab, true}};
  desc.nodes = {ground, tuft};
  return desc;
}

// A game whose main scene script's scenery is `scenery` (Ruby lines), and whose setup scatters a
// set of its own.
void write_game(const std::filesystem::path& game, const std::string& scenery) {
  std::filesystem::create_directories(game / config::kScriptsDirName);
  const std::string code = "class MainScene < SceneScript\n  def scenery\n    ($order ||= []) << :scenery\n" +
                           scenery + "  end\n" + kSetup + "end\n";
  std::string error;
  REQUIRE_MESSAGE(write_text_file(game / config::kScriptsDirName / "main_scene.rb", code, error), error);
}

Scattered laid(const std::filesystem::path& game, const SceneDesc& desc) {
  const GameSettings settings;
  return run_scenery({game, config::kMainSceneName, desc, settings});
}

}  // namespace

TEST_CASE("the editor's scenery lays the scene script's copies on the ground, and setup never runs") {
  const test::TempDir game = test::unique_temp_dir("scenery");
  write_game(game, kPlace);
  const SceneDesc desc = meadow();
  const Scattered scenery = laid(game, desc);
  REQUIRE(scenery.sets().size() == kOneSet);  // (setup's set is not there)
  CHECK(scenery.copies() == kSceneryCopies);
  CHECK(scenery.sets().front().mesh == kTuftMesh);
}

TEST_CASE("in the editor's scenery nothing is spawned, no grass is grown and the scene is not changed") {
  const test::TempDir game = test::unique_temp_dir("scenery_only");
  write_game(game,
             "raise 'spawned' unless Scene.spawn('Tuft').nil? && Scene.spawn_prefab('tuft.glb').nil?\n"
             "raise 'grew' unless Grass.field('Tuft', area: [Vector3[-5, 0, -5], Vector3[5, 0, 5]], ground: "
             "find!('Ground')).count.zero?\n" +
                 std::string(kPlace));
  const SceneDesc desc = meadow();
  const Scattered scenery = laid(game, desc);
  CHECK(scenery.copies() == kSceneryCopies);
  CHECK(desc.meshes.size() == meadow().meshes.size());
}

TEST_CASE("what would change the scene stops the editor's scenery, keeping the copies laid before") {
  const test::TempDir game = test::unique_temp_dir("scenery_refused");
  write_game(game, std::string(kPlace) + "River.new(points: [Vector3[0, 1, 0], Vector3[0, 1, 9]], width: 2.0)\n");
  const SceneDesc desc = meadow();
  const Scattered scenery = laid(game, desc);
  CHECK(scenery.copies() == kSceneryCopies);
  CHECK(desc.nodes.size() == meadow().nodes.size());
}

TEST_CASE("the game lays its scenery before its setup") {
  const test::TempDir game = test::unique_temp_dir("scenery_game");
  write_game(game, kPlace);
  const SceneDesc desc = meadow();
  EngineOptions options;
  options.game_dir = game;
  options.fixed_step = true;
  options.scene = &desc;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  engine.frame(config::kDefaultFixedDeltaSeconds);
  CHECK(engine.scene().scattered().sets().size() == kBothSets);
  CHECK(engine.scene().scattered().copies() == kSceneryCopies + kSetupCopies);
  const RubyResult order = engine.scripts().eval("$order.inspect", "order.rb");
  REQUIRE_MESSAGE(order.ok, order.error);
  CHECK(std::string(RSTRING_PTR(order.value)) == "[:scenery, :setup]");
}

TEST_CASE("the scripts' stamp changes when a script does") {
  const test::TempDir game = test::unique_temp_dir("scenery_stamp");
  write_game(game, kPlace);
  const ScriptsStamp before = scripts_stamp(game);
  CHECK(before.size() == kOneScript);
  CHECK(scripts_stamp(game) == before);
  write_game(game, std::string(kPlace) + std::string(kPlace));
  CHECK(scripts_stamp(game) != before);
}

TEST_CASE("a scene script without a scenery of its own lays nothing in the editor") {
  const test::TempDir game = test::unique_temp_dir("scenery_none");
  std::filesystem::create_directories(std::filesystem::path(game) / config::kScriptsDirName);
  std::string error;
  REQUIRE_MESSAGE(write_text_file(std::filesystem::path(game) / config::kScriptsDirName / "main_scene.rb",
                                  std::string("class MainScene < SceneScript\n") + kSetup + "end\n", error),
                  error);
  CHECK(laid(game, meadow()).sets().empty());
}

TEST_CASE("a scenery may read the input: nothing is held in the editor") {
  const test::TempDir game = test::unique_temp_dir("scenery_input");
  write_game(game, std::string("raise 'held' if Input.down?(:space)\n") + kPlace);
  CHECK(laid(game, meadow()).copies() == kSceneryCopies);
}
