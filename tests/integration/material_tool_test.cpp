// MCP's material tool: a scene's materials listed with their fields and pictures, and one of them
// changed as one checked step on the saved scene or in the editor's open one.

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>

#include "editor/document/scene_document.hpp"
#include "editor/editor_session.hpp"
#include "project/editor_live_tools.hpp"
#include "project/mcp_tools.hpp"
#include "scene/scene_ids.hpp"
#include "scene/shapes/primitives.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::tools;
using mcp::Json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kTool = "material";
constexpr Color kOak{0.4f, 0.25f, 0.1f, 1.0f};
constexpr Color kStone{0.5f, 0.5f, 0.5f, 1.0f};

// A game whose scene has two crates sharing a material, and a wall of its own; and a picture.
struct Game {
  fs::path dir = test::temp_root() / ("redgem-material-tool-" + make_scene_id());
  Game() {
    fs::create_directories(dir / "images");
    fs::copy_file(test::fixture("images/sniff.png"), dir / "images" / "bark.png");
    std::string error;
    auto scene = SceneDocument::create_empty(dir / "scene.glb");
    scene.duplicate(scene.add_primitive(PrimitiveShape::Cube, "Crate", kOak));
    scene.add_primitive(PrimitiveShape::Cube, "Wall", kStone);
    REQUIRE_MESSAGE(scene.save(error), error);
  }
  ~Game() {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  Json call(const Json& args, bool read_only = false) const { return mcp::invoke({dir, read_only, {}}, kTool, args); }
  std::string list(const Json& more = Json::object()) const {
    Json args = more;
    args["action"] = "list";
    return text_of(call(args));
  }
  SceneDocument saved() const {
    auto opened = SceneDocument::open(dir / "scene.glb");
    REQUIRE(std::holds_alternative<SceneDocument>(opened));
    return std::move(std::get<SceneDocument>(opened));
  }
  static std::string text_of(const Json& result) { return result["content"][0]["text"]; }
};

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool ok(const Json& result) { return !result["isError"].get<bool>(); }

Json set(const Json& target, const Json& fields, const Json& textures = Json::object()) {
  Json args = target;
  args["action"] = "set";
  if (!fields.empty()) args["fields"] = fields;
  if (!textures.empty()) args["textures"] = textures;
  return args;
}

int material_called(const SceneDocument& scene, const std::string& name) {
  for (int index = 0; index < scene.material_count(); ++index)
    if (scene.material(index).name == name) return index;
  return kNoIndex;
}

std::unique_ptr<EditorSession> open(const Game& game) {
  auto opened = EditorSession::open(game.dir);
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorSession>>(opened));
  return std::move(std::get<std::unique_ptr<EditorSession>>(opened));
}

}  // namespace

TEST_CASE("material list shows each material, how many objects show it, its fields and pictures") {
  const Game game;
  const std::string all = game.list();
  CHECK(has(all, "2 materials"));
  CHECK(has(all, "Crate (shown by 2 objects): name = Crate, base_color = #"));
  CHECK(has(all, "Wall (shown by 1 object)"));
  CHECK(has(all, "roughness = "));
  CHECK(has(all, "alpha_mode = opaque"));
  CHECK(has(all, "textures: none"));
  const std::string of_wall = game.list({{"object", "Wall"}});
  CHECK(has(of_wall, "1 material\n"));
  CHECK_FALSE(has(of_wall, "Crate"));
  CHECK(has(game.list({{"limit", 1}}), "and 1 more (limit shows more)"));
}

TEST_CASE("material set changes a shared material for every object, and saves it") {
  const Game game;
  const Json done = game.call(set({{"object", "Crate"}}, {{"roughness", 0.3},
                                                          {"metallic", 1},
                                                          {"base_color", "#ff0000"},
                                                          {"emission", "#ffffff"},
                                                          {"emission_strength", 4},
                                                          {"alpha_mode", "blend"},
                                                          {"opacity", 0.5},
                                                          {"double_sided", true}}));
  REQUIRE_MESSAGE(ok(done), done.dump());
  CHECK(has(Game::text_of(done), "set 8 on #"));
  const SceneDocument saved = game.saved();
  const MaterialDesc& crate = saved.material(material_called(saved, "Crate"));
  CHECK(crate.roughness == doctest::Approx(0.3));
  CHECK(crate.metallic == doctest::Approx(1.0));
  CHECK(crate.base_color.r == doctest::Approx(1.0));
  CHECK(crate.base_color.a == doctest::Approx(0.5));
  CHECK(crate.emissive.x == doctest::Approx(4.0));
  CHECK(crate.alpha_mode == AlphaMode::Blend);
  CHECK(crate.double_sided);
  CHECK(has(game.list(), "emission_strength = 4"));
  CHECK(saved.material(material_called(saved, "Wall")).roughness != doctest::Approx(0.3));
}

TEST_CASE("material set puts a picture of the game in a slot, and takes it off with null") {
  const Game game;
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, Json::object(), {{"base_color", "images/bark.png"}}))));
  CHECK(has(game.list({{"object", "Wall"}}), "textures: base_color = bark.png"));
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, Json::object(), {{"base_color", nullptr}}))));
  CHECK(has(game.list({{"object", "Wall"}}), "textures: none"));
  const Json unlit = game.call(set({{"material", "Wall"}}, Json::object(), {{"emission", "images/bark.png"}}));
  CHECK(has(Game::text_of(unlit), "the emission picture shows only with a glow"));
}

TEST_CASE("material set takes a picture only from images/, and a refusal sets nothing") {
  const Game game;
  // The same picture kept elsewhere in the game: at its root, and in another folder.
  fs::copy_file(game.dir / "images" / "bark.png", game.dir / "bark.png");
  fs::create_directories(game.dir / "models");
  fs::copy_file(game.dir / "images" / "bark.png", game.dir / "models" / "bark.png");
  const std::string before = game.list();
  for (const char* outside : {"bark.png", "models/bark.png", "images/../bark.png", "images/missing.png"}) {
    CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"roughness", 0.9}}, {{"base_color", outside}})),
                         doctest::Contains("a picture file in the game's images/ folder"), std::invalid_argument);
  }
  CHECK(game.list() == before);  // neither the picture nor the field beside it was set
  // A subfolder of images/ is still of images/, and goes in.
  fs::create_directories(game.dir / "images" / "wood");
  fs::copy_file(game.dir / "images" / "bark.png", game.dir / "images" / "wood" / "bark.png");
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, Json::object(), {{"base_color", "images/wood/bark.png"}}))));
  CHECK(has(game.list({{"object", "Wall"}}), "textures: base_color = bark.png"));
}

TEST_CASE("material set gives a normal map and an occlusion their strength, and saves both") {
  const Game game;
  const Json done = game.call(set({{"material", "Wall"}}, {{"normal_scale", 2.5}, {"occlusion_strength", 0.4}},
                                  {{"normal", "images/bark.png"}, {"occlusion", "images/bark.png"}}));
  REQUIRE_MESSAGE(ok(done), done.dump());
  CHECK(has(game.list({{"object", "Wall"}}), "normal_scale = 2.5"));
  CHECK(has(game.list({{"object", "Wall"}}), "occlusion_strength = 0.4"));
  const SceneDocument saved = game.saved();  // read back from the file, not the call's answer
  const MaterialDesc& wall = saved.material(material_called(saved, "Wall"));
  CHECK(wall.normal_scale == doctest::Approx(2.5));
  CHECK(wall.occlusion_strength == doctest::Approx(0.4));
  // With the pictures there, the strengths alone can be set.
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, {{"normal_scale", 0.5}, {"occlusion_strength", 1}}))));
  const SceneDocument again = game.saved();
  CHECK(again.material(material_called(again, "Wall")).normal_scale == doctest::Approx(0.5));
  CHECK(again.material(material_called(again, "Wall")).occlusion_strength == doctest::Approx(1.0));
}

TEST_CASE("material set refuses a strength for a slot with no picture, and out of range") {
  const Game game;
  const std::string before = game.list();
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"normal_scale", 2}})),
                       doctest::Contains("normal_scale is kept only with a picture in the normal slot"),
                       std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"occlusion_strength", 0.5}})),
                       doctest::Contains("occlusion_strength is kept only with a picture in the occlusion slot"),
                       std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"normal_scale", 101}}, {{"normal", "images/bark.png"}})),
                       doctest::Contains("normal_scale takes a number from 0 to 100"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(
      game.call(set({{"material", "Wall"}}, {{"occlusion_strength", 2}}, {{"occlusion", "images/bark.png"}})),
      doctest::Contains("occlusion_strength takes a number from 0 to 1"), std::invalid_argument);
  // Taking the picture off in the same call leaves the strength nowhere to be kept.
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, Json::object(), {{"normal", "images/bark.png"}}))));
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"normal_scale", 2}}, {{"normal", nullptr}})),
                       doctest::Contains("kept only with a picture"), std::invalid_argument);
  CHECK_FALSE(has(game.list(), "normal_scale = 2"));
  CHECK(has(before, "normal_scale = 1"));
}

TEST_CASE("material set makes a blended material dithered, and saves it") {
  const Game game;
  CHECK(has(game.list({{"object", "Wall"}}), "dithered = false"));
  // Only a blended material can be dithered, and only true or false says so.
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"dithered", true}})),
                       doctest::Contains("dithered is for alpha_mode blend"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"alpha_mode", "mask"}, {"dithered", true}})),
                       doctest::Contains("dithered is for alpha_mode blend"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"alpha_mode", "blend"}, {"dithered", "yes"}})),
                       doctest::Contains("dithered takes true or false"), std::invalid_argument);
  CHECK(has(game.list({{"object", "Wall"}}), "alpha_mode = opaque"));
  CHECK(has(game.list({{"object", "Wall"}}), "dithered = false"));
  const Json done = game.call(set({{"material", "Wall"}}, {{"alpha_mode", "blend"}, {"dithered", true}}));
  REQUIRE_MESSAGE(ok(done), done.dump());
  CHECK(has(game.list({{"object", "Wall"}}), "dithered = true"));
  const SceneDocument saved = game.saved();  // read back from the file, not the call's answer
  const MaterialDesc& wall = saved.material(material_called(saved, "Wall"));
  CHECK(wall.alpha_mode == AlphaMode::Blend);
  CHECK(wall.dithered);
  // Turning it off alone is taken, and the file stops saying it.
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, {{"dithered", false}}))));
  CHECK(has(game.list({{"object", "Wall"}}), "dithered = false"));
  const SceneDocument again = game.saved();
  CHECK_FALSE(again.material(material_called(again, "Wall")).dithered);
}

TEST_CASE("material set makes a material water, tunes it, and saves both") {
  const Game game;
  CHECK(has(game.list({{"object", "Wall"}}), "water = false"));
  // Water's tuning is for water, and only true or false says whether it is.
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"wave_height", 0.2}})),
                       doctest::Contains("wave_height is for water: give water true too"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"water", "yes"}})),
                       doctest::Contains("water takes true or false"), std::invalid_argument);
  // Out of the range the scene file holds them to, refused whole even with water given.
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"water", true}, {"wave_height", 11}})),
                       doctest::Contains("wave_height takes a number from 0 to 10"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"water", true}, {"wavelength", 0}})),
                       doctest::Contains("wavelength takes a number from 0.05 to 1000"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"water", true}, {"refraction", 0.2}})),
                       doctest::Contains("refraction takes a number from 0 to 0.1"), std::invalid_argument);
  CHECK(has(game.list({{"object", "Wall"}}), "water = false"));
  const Json done = game.call(set({{"material", "Wall"}}, {{"water", true},
                                                           {"wave_height", 0.2},
                                                           {"wavelength", 5},
                                                           {"wave_speed", 2},
                                                           {"absorption_red", 0.5},
                                                           {"absorption_green", 0.2},
                                                           {"absorption_blue", 0.1},
                                                           {"foam_width", 1.5},
                                                           {"refraction", 0.05},
                                                           {"whitecaps", 0.6}}));
  REQUIRE_MESSAGE(ok(done), done.dump());
  const std::string listed = game.list({{"object", "Wall"}});
  CHECK(has(listed, "water = true"));
  CHECK(has(listed, "wave_height = 0.2"));
  CHECK(has(listed, "wavelength = 5"));
  CHECK(has(listed, "absorption_blue = 0.1"));
  CHECK(has(listed, "foam_width = 1.5"));
  CHECK(has(listed, "refraction = 0.05"));
  CHECK(has(listed, "whitecaps = 0.6"));
  const SceneDocument saved = game.saved();  // read back from the file, not the call's answer
  const MaterialDesc& wall = saved.material(material_called(saved, "Wall"));
  CHECK(wall.water.enabled);
  CHECK(wall.water.wave_height == doctest::Approx(0.2));
  CHECK(wall.water.wavelength == doctest::Approx(5.0));
  CHECK(wall.water.speed == doctest::Approx(2.0));
  CHECK(wall.water.absorption.x == doctest::Approx(0.5));
  CHECK(wall.water.absorption.y == doctest::Approx(0.2));
  CHECK(wall.water.absorption.z == doctest::Approx(0.1));
  CHECK(wall.water.foam_width == doctest::Approx(1.5));
  CHECK(wall.water.refraction == doctest::Approx(0.05));
  CHECK(wall.water.whitecaps == doctest::Approx(0.6));
  // With water there, its tuning alone can be set.
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, {{"wave_height", 0.3}}))));
  const SceneDocument tuned = game.saved();
  CHECK(tuned.material(material_called(tuned, "Wall")).water.wave_height == doctest::Approx(0.3));
  // Turning it off alone is taken, and the file keeps its tuning; tuning it while off is not.
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"water", false}, {"wave_height", 0.4}})),
                       doctest::Contains("wave_height is for water"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"water", false}, {"whitecaps", 0.2}})),
                       doctest::Contains("whitecaps is for water"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"whitecaps", 1.5}})),
                       doctest::Contains("whitecaps takes a number from 0 to 1"), std::invalid_argument);
  REQUIRE(ok(game.call(set({{"material", "Wall"}}, {{"water", false}}))));
  CHECK(has(game.list({{"object", "Wall"}}), "water = false"));
  const SceneDocument again = game.saved();
  const MaterialDesc& off = again.material(material_called(again, "Wall"));
  CHECK_FALSE(off.water.enabled);
  CHECK(off.water.wave_height == doctest::Approx(0.3));
}

TEST_CASE("material set refuses a wrong call and changes nothing") {
  const Game game;
  const std::string before = game.list();
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"roughness", 0.5}, {"roughnes", 1}})),
                       doctest::Contains("did you mean roughness"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"metallic", 2}})),
                       doctest::Contains("metallic takes a number from 0 to 1"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wal"}}, {{"metallic", 1}})),
                       doctest::Contains("did you mean Wall?"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "#9"}}, {{"metallic", 1}})), doctest::Contains("no material #9"),
                       std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Crate"}, {"object", "Wall"}}, {{"metallic", 1}})),
                       doctest::Contains("Wall is not drawn with material"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, Json::object(), {{"normal", "../outside.png"}})),
                       doctest::Contains("a picture file in the game's images/ folder"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, Json::object(), {{"bump", "images/bark.png"}})),
                       doctest::Contains("no texture slot bump"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"emission_strength", 2}})),
                       doctest::Contains("needs a color to glow in"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"alpha_cutoff", 0.2}})),
                       doctest::Contains("alpha_cutoff is for alpha_mode mask"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"material", "Wall"}}, {{"name", "Crate"}})),
                       doctest::Contains("another material is called Crate"), std::invalid_argument);
  CHECK_THROWS_AS(game.call(set({{"material", "Wall"}}, Json::object(),
                                {{"base_color", "images/bark.png"}, {"normal", "images/missing.png"}})),
                  std::invalid_argument);
  CHECK_THROWS_AS(game.call(set({{"material", "Wall"}}, Json::object())), std::invalid_argument);
  CHECK(game.list() == before);
  CHECK(ok(game.call(set({{"material", "Wall"}}, {{"alpha_mode", "mask"}, {"alpha_cutoff", 0.2}}))));
  CHECK(has(game.list({{"object", "Wall"}}), "alpha_cutoff = 0.2"));
}

TEST_CASE("material under --read-only keeps list and refuses set") {
  const Game game;
  CHECK(ok(game.call({{"action", "list"}}, true)));
  CHECK_THROWS_AS(game.call(set({{"material", "Wall"}}, {{"metallic", 1}}), true), std::invalid_argument);
}

TEST_CASE("material set in the editor is one undo step, unsaved until save") {
  const Game game;
  auto session = open(game);
  const Json done = invoke_editor(*session, kTool, set({{"material", "Wall"}}, {{"roughness", 0.1}}));
  REQUIRE_MESSAGE(ok(done), done.dump());
  CHECK(has(Game::text_of(done), "unsaved until editor save"));
  const int wall = material_called(session->document(), "Wall");
  CHECK(session->document().material(wall).roughness == doctest::Approx(0.1));
  CHECK(has(Game::text_of(invoke_editor(*session, kTool, {{"action", "list"}})), "roughness = 0.1"));
  CHECK_FALSE(has(game.list(), "roughness = 0.1"));  // (the file is as it was)
  session->undo();
  CHECK(session->document().material(wall).roughness != doctest::Approx(0.1));
}
