// MCP's environment tool: a scene's look (sky, fog, light, effects) listed with its defaults, and
// changed as one checked step on the saved scene or in the editor's open one; and game_shot's
// camera placed anywhere, checked before a picture is taken.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>

#include "editor/document/scene_document.hpp"
#include "editor/editor_session.hpp"
#include "editor/new_object_kinds.hpp"
#include "project/editor_live_tools.hpp"
#include "project/mcp_tools.hpp"
#include "project/shot_command.hpp"
#include "project/tool_play.hpp"
#include "scene/props.hpp"
#include "scene/scene_ids.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;
using mcp::Json;
namespace fs = std::filesystem;
namespace env = props::environment;

namespace {

constexpr const char* kTool = "environment";

// A game whose scene has a ground and a sun, and no environment object.
struct Game {
  fs::path dir = test::temp_root() / ("redgem-environment-tool-" + make_scene_id());
  Game() {
    fs::create_directories(dir);
    std::string error;
    auto scene = SceneDocument::create_empty(dir / "scene.glb");
    scene.add_empty("Ground");
    new_objects::add_object(scene, new_objects::Kind::Sun, "Sun");
    REQUIRE_MESSAGE(scene.save(error), error);
  }
  ~Game() {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  Json call(const Json& args, bool read_only = false) const { return mcp::invoke({dir, read_only, {}}, kTool, args); }
  std::string settings() const { return text_of(call({{"action", "settings"}})); }
  static std::string text_of(const Json& result) { return result["content"][0]["text"]; }
};

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool ok(const Json& result) { return !result["isError"].get<bool>(); }

Json set(const Json& settings) { return {{"action", "set"}, {"settings", settings}}; }

// Low fog over a valley.
Json valley_fog() {
  return {{env::kFogDensity, 0.03},   {env::kFogHeight, 4}, {env::kFogFalloff, 0.25},
          {env::kFogSunScatter, 0.5}, {env::kHaze, 0.0005}, {env::kFogColor, "#c8d0d8"}};
}

// A file of the game, made with its folders: what a sky_image may name (its bytes are the
// renderer's business, not the tool's: the tool asks only that the picture is there).
void write_file(const fs::path& file) {
  fs::create_directories(file.parent_path());
  std::ofstream out(file);
  out << "a picture, for the tool's purposes\n";
  REQUIRE(out.good());
}

std::unique_ptr<EditorSession> open(const Game& game) {
  auto opened = EditorSession::open(game.dir);
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorSession>>(opened));
  return std::move(std::get<std::unique_ptr<EditorSession>>(opened));
}

}  // namespace

TEST_CASE("environment settings lists every setting with its default, and the scene's lights") {
  const Game game;
  const std::string text = game.settings();
  CHECK(has(text, "no environment object"));
  CHECK(has(text, "fog_density = 0.004  (default)"));
  CHECK(has(text, "fog_height = 0  (default)"));
  CHECK(has(text, "fog_sun_scatter = 0  (default)"));
  CHECK(has(text, "haze = 0  (default)"));
  CHECK(has(text, "antialias = \"\"  (default)"));
  CHECK(has(text, "lights ("));
  CHECK(has(text, "Sun"));
}

TEST_CASE("environment set makes an environment object holding only the height fog it was given") {
  const Game game;
  const Json done = game.call(set(valley_fog()));
  REQUIRE_MESSAGE(ok(done), done.dump());
  CHECK(has(Game::text_of(done), "set 6 setting(s)"));
  CHECK(has(Game::text_of(done), "made"));
  const std::string text = game.settings();
  CHECK(has(text, "environment object: "));
  CHECK(has(text, "fog_density = 0.03  (set)"));
  CHECK(has(text, "fog_height = 4  (set)"));
  CHECK(has(text, "fog_falloff = 0.25  (set)"));
  CHECK(has(text, "fog_sun_scatter = 0.5  (set)"));
  CHECK(has(text, "haze = 0.0005  (set)"));
  CHECK(has(text, "fog_color = #c8d0d8  (set)"));
  CHECK(has(text, "bloom = 0.35  (default)"));  // (not the sunset a new GameObject environment starts as)
  REQUIRE(ok(game.call(set({{env::kFogHeight, nullptr}, {env::kBloom, 0.6}}))));
  CHECK(has(game.settings(), "fog_height = 0  (default)"));
  CHECK(has(game.settings(), "bloom = 0.6  (set)"));
  CHECK_FALSE(has(Game::text_of(game.call(set({{env::kBloom, 0.7}}))), "made"));
  REQUIRE(ok(game.call(set({{env::kFogColor, nullptr}, {env::kSkyHorizon, "#ff8040"}, {env::kAntialias, ""}}))));
  CHECK(has(game.settings(), "fog_color = #ffffff  (default)"));  // (a tint: no longer the horizon's color)
}

TEST_CASE("environment settings says when the renderer reads a value otherwise than it was given") {
  const Game game;
  REQUIRE(ok(game.call(set({{env::kBloom, 0.5}}))));
  auto document = mcp::saved_scene({game.dir, false, {}}, Json::object());
  const int index = new_objects::environment_of(document);
  REQUIRE(index != kNoIndex);
  document.set_prop(index, env::kVignette, 3.0);  // (as a script may: it checks the kind alone)
  std::string error;
  REQUIRE_MESSAGE(document.save(error), error);
  CHECK(has(game.settings(), "vignette = 1  (set as 3)"));
}

TEST_CASE("environment set refuses a wrong setting and changes nothing") {
  const Game game;
  Json wrong = valley_fog();
  wrong[env::kHaze] = -1;
  CHECK_THROWS_WITH_AS(game.call(set(wrong)), doctest::Contains("haze takes a number 0 or more"),
                       std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{"fog_dencity", 0.02}})), doctest::Contains("did you mean fog_density"),
                       std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{env::kMsaa, 3.5}})), doctest::Contains("whole number"), std::invalid_argument);
  CHECK_THROWS_WITH_AS(game.call(set({{env::kFogColor, {1, 0, 0}}})), doctest::Contains("not [1,0,0]"),
                       std::invalid_argument);
  CHECK_THROWS_AS(game.call(set(Json::object())), std::invalid_argument);
  CHECK(has(game.settings(), "no environment object"));
}

TEST_CASE("environment set takes a sky_image only when the picture is in images/") {
  const Game game;
  write_file(game.dir / "images" / "night.hdr");
  write_file(game.dir / "images" / "skies" / "dawn.png");
  write_file(game.dir / "images" / "Day.PNG");
  write_file(game.dir / "images" / "notes.txt");
  write_file(game.dir / "secret.png");  // (in the game, but not in images/)
  // A missing picture, one that would leave images/, and a file no sky extension reaches: each
  // refused whole, with the settings it came with, and nothing made or saved.
  for (const char* name : {"nowhere", "../secret", "notes"}) {
    const Json settings = {{env::kSkyImage, name}, {env::kFogDensity, 0.03}};
    CHECK_THROWS_WITH_AS(game.call(set(settings)), doctest::Contains("is not in images/"), std::invalid_argument);
  }
  const std::string absolute = (game.dir / "images" / "night.hdr").string();
  CHECK_THROWS_WITH_AS(game.call(set({{env::kSkyImage, absolute}})), doctest::Contains("is not in images/"),
                       std::invalid_argument);
  CHECK(has(game.settings(), "no environment object"));
  // As the renderer looks for it: without its extension, in a subfolder, or named whole.
  for (const char* name : {"night", "skies/dawn.png", "Day.PNG"}) {
    REQUIRE_MESSAGE(ok(game.call(set({{env::kSkyImage, name}}))), name);
    CHECK(has(game.settings(), std::string("sky_image = ") + name + "  (set)"));
  }
  // No picture again, either way of saying it.
  REQUIRE(ok(game.call(set({{env::kSkyImage, ""}}))));
  CHECK(has(game.settings(), "sky_image = \"\"  (set)"));
  REQUIRE(ok(game.call(set({{env::kSkyImage, "night"}}))));
  REQUIRE(ok(game.call(set({{env::kSkyImage, nullptr}}))));
  CHECK(has(game.settings(), "sky_image = \"\"  (default)"));
}

TEST_CASE("environment under --read-only keeps settings and refuses set") {
  const Game game;
  CHECK(ok(game.call({{"action", "settings"}}, true)));
  CHECK_THROWS_AS(game.call(set(valley_fog()), true), std::invalid_argument);
  CHECK(has(game.settings(), "no environment object"));
}

TEST_CASE("environment set in the editor is one undo step, unsaved until save") {
  const Game game;
  auto session = open(game);
  // A sky picture that is not in images/ is refused in the open scene too, changing nothing
  // (the editor answers a refused call with an error result, where the files throw).
  const Json refused = invoke_editor(*session, kTool, set({{env::kSkyImage, "nowhere"}}));
  CHECK_FALSE(ok(refused));
  CHECK(has(Game::text_of(refused), "is not in images/"));
  CHECK(new_objects::environment_of(session->document()) == kNoIndex);
  const Json done = invoke_editor(*session, kTool, set(valley_fog()));
  REQUIRE_MESSAGE(ok(done), done.dump());
  CHECK(has(Game::text_of(done), "unsaved until editor save"));
  CHECK(session->document().dirty());
  const int made = new_objects::environment_of(session->document());
  REQUIRE(made != kNoIndex);
  CHECK(get_number(session->document().node(made).props, env::kFogHeight) == doctest::Approx(4.0));
  CHECK(has(Game::text_of(invoke_editor(*session, kTool, {{"action", "settings"}})), "fog_height = 4  (set)"));
  CHECK(has(game.settings(), "no environment object"));  // (the file is as it was)
  session->undo();
  CHECK(new_objects::environment_of(session->document()) == kNoIndex);
}

TEST_CASE("a camera pose leaves one still camera, looking from that point at the other") {
  SceneDesc scene;
  NodeDesc player;
  player.name = "Player";
  player.camera = CameraDesc{};
  scene.nodes.push_back(player);
  place_camera(scene, {{0.0f, 10.0f, 10.0f}, {0.0f, 0.0f, 0.0f}});
  REQUIRE(scene.nodes.size() == 2);
  CHECK_FALSE(scene.nodes[0].camera.has_value());
  const NodeDesc& camera = scene.nodes[1];
  CHECK(camera.name == kPoseCameraName);
  REQUIRE(camera.camera.has_value());
  const Vec3 forward = camera.local.forward();
  CHECK(forward.y == doctest::Approx(-0.7071f).epsilon(0.001));
  CHECK(forward.z == doctest::Approx(-0.7071f).epsilon(0.001));
}

TEST_CASE("redgem shot refuses a pose that is not two points apart, or one given with --camera") {
  const Game game;
  const std::string folder = game.dir.string();
  const std::string out = (game.dir / "out.png").string();
  for (const std::vector<std::string>& line :
       {std::vector<std::string>{folder, out, "--from", "1,2", "--look-at", "0,0,0"},
        std::vector<std::string>{folder, out, "--from", "1,2,3"},
        std::vector<std::string>{folder, out, "--from", "-1,2,3", "--look-at", "-1,2,3"}}) {
    const ToolResult result = run_shot_command(line);
    CHECK(result.exit_code == kExitUsage);
    CHECK(has(result.err + result.out, "--from and --look-at go together"));
  }
  const ToolResult both = run_shot_command({folder, out, "--from", "-1,2,3", "--look-at", "0,0,0", "--camera", "Sun"});
  CHECK(has(both.err, "not both"));
  CHECK_FALSE(fs::exists(out));
}

TEST_CASE("redgem shot refuses a --fov outside the lens range camera_fov takes") {
  const Game game;
  const std::string folder = game.dir.string();
  const std::string out = (game.dir / "out.png").string();
  for (const char* fov : {"2", "200", "wide"}) {
    const ToolResult result = run_shot_command({folder, out, "--from", "0,5,10", "--look-at", "0,0,0", "--fov", fov});
    CHECK(result.exit_code == kExitUsage);
    CHECK(has(result.err + result.out, "--fov is the vertical field of view in degrees, 5 to 150"));
  }
  CHECK_FALSE(fs::exists(out));
}
