// Grass.field, as scripts use it: patches of blades the graphics card grows, laid on the ground of
// a running game.

#include <doctest/doctest.h>

#include <cstddef>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include <mruby.h>
#include <mruby/string.h>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "scene/props.hpp"
#include "scene/scatter.hpp"
#include "scene/shapes/primitives.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr float kGroundHeight = 2.0f;  // meters: where the ground lies
constexpr float kGroundScale = 4.0f;   // of the 10 m plane: from -20 to 20 m
constexpr int kGroundMesh = 0;
constexpr int kTuftMesh = 1;
constexpr int kTuftMaterial = 0;
constexpr const char* kField =
    "Grass.field('Tuft', area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], ground: Scene.find('Ground'), "
    "spacing: 2.0, seed: 3, blades: 40, segments: 4, length: 0.2..0.6, width: 0.01, "
    "lods: [[0.5, 2, 10.0], [0.25, 1, 20.0]], fade: 2.0)";
constexpr std::size_t kCells = 100;  // 20 m by 20 m of 2 m cells
constexpr int kBlades = 40;
constexpr float kTolerance = 1e-3f;

// A camera, a ground with a collider and a tuft whose material the blades are drawn with.
SceneDesc meadow() {
  SceneDesc desc;
  MaterialDesc grass;
  grass.name = "Grass";
  desc.materials = {grass};
  PrimitiveDesc tuft = make_primitive(PrimitiveShape::Cube);
  tuft.material = kTuftMaterial;
  desc.meshes = {MeshDesc{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}},
                 MeshDesc{"Tuft", {tuft}, {}, {}, {}}};
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = kGroundMesh;
  ground.local.position = {0.0f, kGroundHeight, 0.0f};
  ground.local.scale = Vec3::one() * kGroundScale;
  ground.props = {{props::kCollider, std::string(props::kColliderMesh)}};
  NodeDesc template_node;
  template_node.name = "Tuft";
  template_node.mesh = kTuftMesh;
  template_node.props = {{props::kPrefab, true}};
  desc.nodes = {camera, ground, template_node};
  return desc;
}

std::unique_ptr<Engine> engine_for(const SceneDesc& scene) {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.scene = &scene;
  options.save_file = redgem::test::temp_root() / "redgem-grass-test" / "save.json";  // never written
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

const MeshDesc& mesh_of(Engine& engine, int mesh) {
  return engine.scene_desc().meshes.at(static_cast<std::size_t>(mesh));
}

}  // namespace

TEST_CASE("Grass.field lays a patch of blades in every cell of the ground, and says how many") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, std::string("$field = ") + kField + "; $field.count") == std::to_string(kCells));
  REQUIRE(engine->scene().scattered().sets().size() == 1);
  const ScatterSet& set = engine->scene().scattered().sets().front();
  CHECK(set.places.size() == kCells);
  for (const Transform& place : set.places)
    CHECK(place.position.y == doctest::Approx(kGroundHeight).epsilon(kTolerance));
  const MeshDesc& blades = mesh_of(*engine, set.mesh);
  CHECK(blades.blades.blades == kBlades);
  CHECK(blades.blades.segments == 4);
  CHECK(blades.blades.shortest == doctest::Approx(0.2f));
  CHECK(blades.blades.longest == doctest::Approx(0.6f));
  CHECK(blades.primitives.front().material == kTuftMaterial);
}

TEST_CASE("a field's lighter levels draw fewer blades, each wider, from their distances") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine, kField);
  const ScatterSet& set = engine->scene().scattered().sets().front();
  REQUIRE(set.lods.size() == 2);
  CHECK(set.lods[0].from == doctest::Approx(10.0f));
  const MeshDesc& half = mesh_of(*engine, set.lods[0].mesh);
  CHECK(half.blades.blades == kBlades / 2);
  CHECK(half.blades.segments == 2);
  CHECK(half.blades.widen == doctest::Approx(1.41421f).epsilon(kTolerance));
  const MeshDesc& quarter = mesh_of(*engine, set.lods[1].mesh);
  CHECK(quarter.blades.blades == kBlades / 4);
  CHECK(quarter.blades.widen == doctest::Approx(2.0f).epsilon(kTolerance));
}

TEST_CASE("a field is taken away as a scatter set is") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, std::string("f = ") + kField + "; f.remove") == "true");
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("Grass.field refuses a look or levels out of their range, before laying anything") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string start =
      "Grass.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground')";
  CHECK(fails(*engine, start + ", blades: 0)"));
  CHECK(fails(*engine, start + ", segments: 20)"));
  CHECK(fails(*engine, start + ", length: 0.8..0.2)"));
  CHECK(fails(*engine, start + ", width: 0)"));
  CHECK(fails(*engine, start + ", curl: 5.0)"));
  CHECK(fails(*engine, start + ", lods: [[0.0, 1, 10.0]])"));
  CHECK(fails(*engine, start + ", lods: [[0.5, 1, 10.0], [0.25, 1, 5.0]])"));
  CHECK(fails(*engine, start + ", lods: [[0.25, 1, 10.0], [0.5, 1, 20.0]])"));             // more blades than before
  CHECK(fails(*engine, start + ", lods: [[0.5, 1, 10.0], [0.25, 2, 20.0]])"));             // more segments than before
  CHECK(fails(*engine, start + ", fade: 6.0, lods: [[0.5, 2, 10.0], [0.25, 1, 14.0]])"));  // within the fade
  const RubyResult near_end =
      engine->scripts().eval(start + ", fade: 6.0, lods: [[0.5, 2, 52.0]], cover_from: 55.0)", "bad.rb");
  CHECK(near_end.error.find("too near where the field ends") != std::string::npos);
  CHECK(fails(*engine, start + ", spacing: 0.0)"));
  CHECK(fails(*engine, "Grass.field('Tuft', area: [Vector3.zero, Vector3.one], ground: nil)"));
  CHECK(fails(*engine, start + ", least: 0.3)"));
  CHECK(fails(*engine, start + ", impostor_from: 50.0)"));  // blades have no mesh to take pictures of
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("a field with more cells than the scene can draw is refused before any is placed") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::size_t meshes = engine->scene_desc().meshes.size();
  // 20,000 by 20,000 cells: placing them first would take minutes and gigabytes.
  CHECK(fails(*engine,
              "Grass.field('Tuft', area: [Vector3[-500, 0, -500], Vector3[500, 0, 500]], "
              "ground: Scene.find('Ground'), spacing: 0.05)"));
  CHECK(engine->scene().scattered().sets().empty());
  CHECK(engine->scene_desc().meshes.size() == meshes);  // no blade meshes left behind
}

TEST_CASE("a field's tufts, seed stems and tones reach its blade mesh") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine,
       "Grass.field('Tuft', area: [Vector3[-2, 0, -2], Vector3[2, 0, 2]], ground: Scene.find('Ground'), "
       "tufts: 4, tuft_radius: 0.1, fan: 0.5, tuft_heights: 0.3, stems: 0.2, head: 0.25, head_width: 0.02, "
       "stem_length: 1.4, spikelets: 6, spikelet_length: 0.2, spread: 0.7, dry: 0.1, heart: 0.5, brightness: 0.2, "
       "dry_tips: 0.4, "
       "head_tint: [0.9, 0.8, 0.5], "
       "dry_tint: Vector3[1.0, 0.9, 0.7])");
  const BladeLook& look = mesh_of(*engine, engine->scene().scattered().sets().front().mesh).blades;
  CHECK(look.tufts == 4);
  CHECK(look.tuft_radius == doctest::Approx(0.1f));
  CHECK(look.fan == doctest::Approx(0.5f));
  CHECK(look.tuft_heights == doctest::Approx(0.3f));
  CHECK(look.stems == doctest::Approx(0.2f));
  CHECK(look.head == doctest::Approx(0.25f));
  CHECK(look.head_width == doctest::Approx(0.02f));
  CHECK(look.stem_length == doctest::Approx(1.4f));
  CHECK(look.spikelets == 6);
  CHECK(look.spikelet_length == doctest::Approx(0.2f));
  CHECK(look.spread == doctest::Approx(0.7f));
  CHECK(look.dry == doctest::Approx(0.1f));
  CHECK(look.heart == doctest::Approx(0.5f));
  CHECK(look.brightness == doctest::Approx(0.2f));
  CHECK(look.dry_tips == doctest::Approx(0.4f));
  CHECK(look.head_tint.z == doctest::Approx(0.5f));
  CHECK(look.dry_tint.z == doctest::Approx(0.7f));
}

TEST_CASE("Grass.field refuses tufts, stems or tones out of their range") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string start =
      "Grass.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground')";
  CHECK(fails(*engine, start + ", tufts: 100)"));
  CHECK(fails(*engine, start + ", stems: 1.5)"));
  CHECK(fails(*engine, start + ", dry: -0.1)"));
  CHECK(fails(*engine, start + ", dry_tips: 1.5)"));
  CHECK(fails(*engine, start + ", head_tint: [3.0, 0.0, 0.0])"));
  CHECK(fails(*engine, start + ", head_tint: [0.9, 0.8])"));
  CHECK(fails(*engine, start + ", stem_length: 0.5)"));
  CHECK(fails(*engine, start + ", spikelets: 40)"));
  CHECK(fails(*engine, start + ", spread: 2.0)"));
  CHECK(engine->scene().scattered().sets().empty());
}

namespace {

constexpr const char* kCover =
    "GroundCover.field('Tuft', area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], ground: Scene.find('Ground'), "
    "spacing: 2.0, seed: 3, cards: 12, atlas: [4, 2], size: 0.1..0.3, aspect: 0.8, lie: 0.5..1.4, curl: -0.3, "
    "lods: [[0.5, 1, 10.0]], fade: 2.0)";
constexpr int kCards = 12;
constexpr float kAspect = 0.8f;  // kCover's look, as it says it
constexpr float kLeastLean = 0.5f;
constexpr float kMostLean = 1.4f;
constexpr float kCurlUp = -0.3f;
constexpr float kSmallest = 0.1f;
constexpr float kLargest = 0.3f;

}  // namespace

TEST_CASE("GroundCover.field lays a patch of atlas cards in every cell of the ground, and says how many") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, std::string("$cover = ") + kCover + "; $cover.count") == std::to_string(kCells));
  REQUIRE(engine->scene().scattered().sets().size() == 1);
  const ScatterSet& set = engine->scene().scattered().sets().front();
  CHECK(set.places.size() == kCells);
  const BladeLook& look = mesh_of(*engine, set.mesh).blades;
  CHECK(look.draws_cards());
  CHECK(look.blades == kCards);
  CHECK(look.cards.columns == 4);
  CHECK(look.cards.rows == 2);
  CHECK(look.cards.aspect == doctest::Approx(kAspect));
  CHECK(look.cards.least_tilt == doctest::Approx(kLeastLean));
  CHECK(look.tilt == doctest::Approx(kMostLean));
  CHECK(look.curl == doctest::Approx(kCurlUp));  // (a card's tip may curl up)
  CHECK(look.shortest == doctest::Approx(kSmallest));
  CHECK(look.longest == doctest::Approx(kLargest));
  REQUIRE(set.lods.size() == 1);
  const BladeLook& half = mesh_of(*engine, set.lods[0].mesh).blades;
  CHECK(half.draws_cards());
  CHECK(half.blades == kCards / 2);
  CHECK(ruby(*engine, "$cover.remove") == "true");
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("GroundCover.field gives each cell its own share and lean, and crossed cards stand in pairs") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string field =
      "GroundCover.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground'), "
      "cards: 6, atlas: [2, 1], weights: [3, 1], lies: [1.2..1.5, 0.1], crossed: true, lods: [[0.4, 1, 1.0]], "
      "fade: 0.2)";
  CHECK(ruby(*engine, "$cells = " + field + "; $cells.count") != "0");
  const ScatterSet& set = engine->scene().scattered().sets().front();
  const BladeLook& look = mesh_of(*engine, set.mesh).blades;
  CHECK(look.cards.crossed);
  CHECK(look.blades == 6);  // three pairs
  REQUIRE(set.lods.size() == 1);
  CHECK(mesh_of(*engine, set.lods[0].mesh).blades.blades == 2);         // (1.2 pairs: one whole pair)
  const std::vector<float> cells{0.75f, 1.2f, 1.5f, 1.0f, 0.1f, 0.1f};  // shares up to each cell, then its leans
  REQUIRE(look.cards.cells.size() == cells.size());
  for (std::size_t at = 0; at < cells.size(); ++at) CHECK(look.cards.cells[at] == doctest::Approx(cells[at]));
}

TEST_CASE("GroundCover.field refuses cell looks that miss a cell or weigh nothing") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string start =
      "GroundCover.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground'), "
      "atlas: [2, 1]";
  CHECK(fails(*engine, start + ", weights: [1])"));
  CHECK(fails(*engine, start + ", weights: [0, 0])"));
  CHECK(fails(*engine, start + ", lies: [0.1, 2.0])"));
  CHECK(fails(*engine,
              "GroundCover.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground'), "
              "atlas: [8, 8], weights: Array.new(64, 1))"));  // (more cells than the shader holds)
  CHECK(fails(*engine,
              "Grass.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground'), "
              "cell_looks: [1, 0.1, 0.2])"));  // (blades have no cells)
  CHECK(engine->scene().scattered().sets().empty());
}

TEST_CASE("a removed field lets its blade meshes go, levels included") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  ruby(*engine, std::string("$gone = ") + kField);
  const ScatterSet set = engine->scene().scattered().sets().front();
  CHECK(ruby(*engine, "$gone.remove") == "true");
  CHECK(mesh_of(*engine, set.mesh).primitives.empty());
  for (const ScatterLod& lod : set.lods) CHECK(mesh_of(*engine, lod.mesh).primitives.empty());
  CHECK_FALSE(mesh_of(*engine, kTuftMesh).primitives.empty());  // (the template's own mesh stays)
  CHECK(ruby(*engine, "$gone.remove") == "false");
  ruby(*engine, std::string("$cleared = ") + kField);
  const ScatterSet cleared = engine->scene().scattered().sets().front();
  ruby(*engine, "Scatter.clear");
  CHECK(mesh_of(*engine, cleared.mesh).primitives.empty());  // (Scatter.clear takes fields' meshes too)
}

TEST_CASE("GroundCover.field refuses an atlas or a lean out of their range, and blades never curl up") {
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  const std::string start =
      "GroundCover.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground')";
  CHECK(fails(*engine, start + ", atlas: [4])"));
  CHECK(fails(*engine, start + ", atlas: [0, 2])"));
  CHECK(fails(*engine, start + ", atlas: [40, 2])"));
  CHECK(fails(*engine, start + ", lie: 1.4..0.5)"));  // (the least lean over the most)
  CHECK(fails(*engine, start + ", lie: 0.0..2.0)"));
  CHECK(fails(*engine, start + ", aspect: 0.0)"));
  CHECK(fails(*engine, start + ", curl: -5.0)"));
  CHECK(fails(*engine, start + ", tilt: 0.3)"));   // (lie: says it)
  CHECK(fails(*engine, start + ", blades: 60)"));  // (cards: says it)
  CHECK(fails(*engine,
              "Grass.field('Tuft', area: [Vector3[-1, 0, -1], Vector3[1, 0, 1]], ground: Scene.find('Ground'), "
              "curl: -0.3)"));
  CHECK(engine->scene().scattered().sets().empty());
}

namespace {

// 320 by 320 cells of 6.25 cm over 20 m by 20 m, with two lighter levels: when every level took
// its own records, one such field took more than the scene's budget.
constexpr const char* kDenseCover =
    "GroundCover.field('Tuft', area: [Vector3[-10, 0, -10], Vector3[10, 0, 10]], ground: Scene.find('Ground'), "
    "spacing: 0.0625, cards: 12, atlas: [4, 2], lods: [[0.5, 1, 10.0], [0.25, 1, 20.0]], fade: 2.0)";
constexpr std::size_t kDenseCells = 320 * 320;
constexpr std::size_t kDenseLevels = 3;  // the base level and its two lighter ones
constexpr std::size_t kFitting = 2;      // fields of kDenseCells within the budget

}  // namespace

TEST_CASE("a ground cover's lighter levels take none of the budget: a copy counts once, whatever its levels") {
  static_assert(kDenseCells * kDenseLevels > kMaxScatteredCopies, "with each level counted, one field is over");
  static_assert(kDenseCells * (kFitting + 1) > kMaxScatteredCopies, "a third field is over");
  const SceneDesc scene = meadow();
  auto engine = engine_for(scene);
  CHECK(ruby(*engine, std::string("$a = ") + kDenseCover + "; $a.count") == std::to_string(kDenseCells));
  CHECK(ruby(*engine, std::string("$b = ") + kDenseCover + "; $b.count") == std::to_string(kDenseCells));
  CHECK(engine->scene().scattered().copies() == kFitting * kDenseCells);
  const RubyResult third = engine->scripts().eval(kDenseCover, "over.rb");
  CHECK_FALSE(third.ok);
  CHECK(third.error.find("at most 262144 scattered copies") != std::string::npos);
  CHECK(engine->scene().scattered().sets().size() == kFitting);
}
