// A script hiding or tinting an object reaches the levels of detail made for it as the game
// loaded (scene/auto_lods.hpp), so it looks the same from every distance.
#include <doctest/doctest.h>

#include "detail_meshes.hpp"
#include "physics_game.hpp"
#include "scene/auto_lods.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

namespace {

constexpr int kCells = 24;

SceneDesc sheet_scene() {
  NodeDesc sheet;
  sheet.name = "Sheet";
  sheet.mesh = 0;
  SceneDesc desc = scene_with({sheet});
  desc.materials.emplace_back();
  desc.meshes.push_back(test::rolling_sheet(kCells, 0));
  auto_lods::add_levels(desc, {});
  return desc;
}

}  // namespace

TEST_CASE("hiding or tinting an object from a script hides or tints its levels of detail too") {
  const TempGame game(kShooterGame);
  const SceneDesc desc = sheet_scene();
  auto engine = engine_for(game, desc);
  const GameObject& sheet = engine->scene().at(engine->scene().find("Sheet"));
  REQUIRE_FALSE(sheet.children.empty());
  ruby(*engine, "$sheet = Scene.find('Sheet'); $sheet.visible = false; $sheet.tint = [0.25, 0.5, 0.75]");
  for (const ObjectId child : sheet.children) {
    const GameObject& level = engine->scene().at(child);
    CHECK_FALSE(level.visible);
    CHECK(level.tint.x == doctest::Approx(0.25f));
    CHECK(level.tint.z == doctest::Approx(0.75f));
  }
}

TEST_CASE("scripts do not see the levels made as the game loaded among an object's children") {
  const TempGame game(kShooterGame);
  auto engine = engine_for(game, sheet_scene());
  REQUIRE_FALSE(engine->scene().at(engine->scene().find("Sheet")).children.empty());
  CHECK(number(*engine, "Scene.find('Sheet').children.size") == 0.0f);
}
