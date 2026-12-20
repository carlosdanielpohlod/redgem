#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "app/game_settings.hpp"
#include "app/app_config.hpp"
#include "physics/physics_config.hpp"
#include "project/game_checks.hpp"
#include "temp_dirs.hpp"

using namespace redgem;

namespace {

constexpr int kWidth = 800;
constexpr int kHeight = 450;
constexpr int kVersionCode = 3;

// A game folder of the test's own, with the game.json given.
std::filesystem::path game_saying(const std::string& json) {
  const std::filesystem::path dir = redgem::test::temp_root() / "redgem_game_settings_test" / "Coin Rush";
  std::filesystem::remove_all(dir.parent_path());
  std::filesystem::create_directories(dir);
  if (!json.empty()) std::ofstream(dir / kGameSettingsFile) << json;
  return dir;
}

// The game.json written in the folder, read whole and closed again (Windows removes no open file).
std::string saved_text(const std::filesystem::path& game) {
  std::ifstream file(game / kGameSettingsFile);
  return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("a game that says nothing is named after its folder and gets the engine's window") {
  const GameManifest manifest = read_game_manifest(game_saying(""));
  CHECK(manifest.settings.title == "Coin Rush");
  CHECK(manifest.settings.window_width == config::kWindowWidth);
  CHECK(manifest.settings.window_height == config::kWindowHeight);
  CHECK(manifest.settings.android.package.empty());
  CHECK(manifest.settings.android.version_code == 1);
  CHECK(manifest.android_error.empty());
  CHECK(std::string(kGameSettingsFile) == "game.json");
}

TEST_CASE("one reading of game.json gives the game's settings and its Android app's") {
  const std::filesystem::path game = game_saying(R"({"title": "Coins!", "window_width": 800, "window_height": 450,
      "android": {"package": "com.studio.coins", "version_code": 3, "version_name": "0.3"}})");
  const GameManifest manifest = read_game_manifest(game);
  CHECK(manifest.android_error.empty());
  CHECK(manifest.settings.title == "Coins!");
  CHECK(manifest.settings.window_width == kWidth);
  CHECK(manifest.settings.window_height == kHeight);
  CHECK(manifest.settings.android.package == "com.studio.coins");
  CHECK(manifest.settings.android.version_code == kVersionCode);
  CHECK(manifest.settings.android.version_name == "0.3");
  CHECK(read_game_settings(game).android.package == "com.studio.coins");
}

TEST_CASE("an Android section that cannot be used is said, and the game still has its settings") {
  const GameManifest manifest =
      read_game_manifest(game_saying(R"({"title": "Coins!", "window_width": 800, "android": {"package": "Coins"}})"));
  CHECK(manifest.android_error.find("game.json: android.package") == 0);
  CHECK(manifest.settings.title == "Coins!");
  CHECK(manifest.settings.window_width == kWidth);
}

TEST_CASE("saving the settings leaves the Android section of the file as it was") {
  const std::filesystem::path game = game_saying(R"({"android": {"package": "com.studio.coins"}, "mine": 7})");
  GameSettings settings = read_game_settings(game);
  settings.title = "Renamed";
  settings.android.package = "com.other.app";  // not what this writes
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  const GameSettings saved = read_game_settings(game);
  CHECK(saved.title == "Renamed");
  CHECK(saved.android.package == "com.studio.coins");
  std::filesystem::remove_all(game.parent_path());
}

TEST_CASE("a game's id is read from game.json, and a game without one has none") {
  CHECK(read_game_manifest(game_saying("")).settings.id.empty());
  CHECK(read_game_manifest(game_saying(R"({"title": "Coins!"})")).settings.id.empty());
  const GameManifest manifest = read_game_manifest(game_saying(R"({"id": "com.studio.coins"})"));
  CHECK(manifest.settings.id == "com.studio.coins");
  CHECK(manifest.id_error.empty());
  CHECK(read_game_settings(game_saying(R"({"id": "coin-rush-3fa2c1b0"})")).id == "coin-rush-3fa2c1b0");
}

TEST_CASE("an id is small letters, digits, dots, dashes and underscores, between letters or digits") {
  for (const char* good : {"a", "coins", "coin-rush", "coin_rush", "com.studio.coins", "3d-maze", "a.b-c_d9"}) {
    CAPTURE(good);
    CHECK(valid_game_id(good));
  }
  for (const char* bad : {"", "Coins", "coin rush", "../coins", "a/b", "a\\b", ".coins", "coins.", "-coins", "coins_",
                          "a..b", "coins\n", "c\xc3\xa7"}) {
    CAPTURE(bad);
    CHECK_FALSE(valid_game_id(bad));
  }
  CHECK(valid_game_id(std::string(kMaxGameIdLength, 'a')));
  CHECK_FALSE(valid_game_id(std::string(kMaxGameIdLength + 1, 'a')));
}

TEST_CASE("an id that cannot be used is said, and the game has none: the rest of its settings stand") {
  for (const char* json : {R"({"title": "Coins!", "id": "Coin Rush"})", R"({"title": "Coins!", "id": 7})",
                           R"({"title": "Coins!", "id": "../../other"})"}) {
    CAPTURE(json);
    const GameManifest manifest = read_game_manifest(game_saying(json));
    CHECK(manifest.id_error.find("game.json: id must look like com.mystudio.mygame or my-game") == 0);
    CHECK(manifest.settings.id.empty());
    CHECK(manifest.settings.title == "Coins!");
    CHECK(manifest.android_error.empty());
  }
}

TEST_CASE("saving the settings keeps the game's id, and writes one given to a game that had none") {
  const std::filesystem::path game = game_saying(R"({"id": "com.studio.coins", "title": "Coins!"})");
  GameSettings settings = read_game_settings(game);
  settings.title = "Renamed";
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  CHECK(read_game_settings(game).id == "com.studio.coins");
  CHECK(read_game_settings(game).title == "Renamed");
  // Settings that carry no id leave the file's alone.
  settings.id.clear();
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  CHECK(read_game_settings(game).id == "com.studio.coins");

  const std::filesystem::path plain = game_saying(R"({"title": "Coins!"})");
  settings = read_game_settings(plain);
  settings.id = "coins-3fa2c1b0";
  REQUIRE_MESSAGE(write_game_settings(plain, settings, error), error);
  CHECK(read_game_settings(plain).id == "coins-3fa2c1b0");
  std::filesystem::remove_all(plain.parent_path());
}

TEST_CASE("a game says its studio in game.json, as text that cannot drive a terminal; one that does not has none") {
  CHECK(read_game_settings(game_saying("")).studio.empty());
  CHECK(read_game_settings(game_saying(R"({"studio": "Pine Hill"})")).studio == "Pine Hill");
  CHECK(read_game_settings(game_saying(R"({"studio": 7})")).studio.empty());
  CHECK(read_game_settings(game_saying("{\"studio\": \"Pine\\u001b[2JHill\"}")).studio == "Pine?[2JHill");
  std::filesystem::remove_all(game_saying("").parent_path());
}

TEST_CASE("saving the settings writes the studio, and leaves the file's alone when they carry none") {
  const std::filesystem::path game = game_saying(R"({"title": "Coins!"})");
  GameSettings settings = read_game_settings(game);
  settings.studio = "Pine Hill";
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  CHECK(read_game_settings(game).studio == "Pine Hill");
  settings.studio.clear();
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  CHECK(read_game_settings(game).studio == "Pine Hill");
  std::filesystem::remove_all(game.parent_path());
}

TEST_CASE("game.json says how the game is shown until its player chooses otherwise") {
  const GameSettings plain = read_game_settings(game_saying(R"({"window_width": 800, "window_height": 450})"));
  CHECK(plain.display.resolution == SurfaceSize{kWidth, kHeight});
  CHECK(plain.display.mode == WindowMode::Windowed);
  CHECK(plain.display.vsync);
  CHECK(plain.display.fps_cap == config::kTargetFps);
  const GameSettings shown = read_game_settings(
      game_saying(R"({"fullscreen": true, "vsync": false, "fps_cap": 144, "render_scale": 0.75, "quality": "high"})"));
  CHECK(shown.display.mode == WindowMode::Fullscreen);
  CHECK_FALSE(shown.display.vsync);
  CHECK(shown.display.fps_cap == 144);
  CHECK(shown.display.render_scale == doctest::Approx(0.75f));
  CHECK(shown.display.quality == QualityPreset::High);
  CHECK(shown.display.resolution == SurfaceSize{config::kWindowWidth, config::kWindowHeight});
  const GameSettings odd = read_game_settings(game_saying(R"({"fullscreen": "yes", "render_scale": 9})"));
  CHECK(odd.display.mode == WindowMode::Windowed);
  CHECK(odd.display.render_scale == kLargestRenderScale);
}

TEST_CASE("game.json says how many threads solve the game's physics, and one is what a game that does not say gets") {
  constexpr int kFourThreads = 4;
  CHECK(read_game_manifest(game_saying("")).settings.physics_threads == config::kDefaultPhysicsThreads);
  CHECK(read_game_manifest(game_saying(R"({"physics": {"layers": ["default"]}})")).settings.physics_threads ==
        config::kDefaultPhysicsThreads);
  const GameManifest manifest = read_game_manifest(game_saying(R"({"physics": {"threads": 4}})"));
  CHECK(manifest.settings.physics_threads == kFourThreads);
  CHECK(manifest.physics_warnings.empty());
}

TEST_CASE("threads game.json cannot give the physics are said, and the physics is solved on one") {
  for (const char* json : {R"({"physics": {"threads": 0}})", R"({"physics": {"threads": 33}})",
                           R"({"physics": {"threads": "many"}})", R"({"physics": {"threads": 2.5}})"}) {
    const GameManifest manifest = read_game_manifest(game_saying(json));
    CHECK(manifest.settings.physics_threads == config::kDefaultPhysicsThreads);
    REQUIRE(manifest.physics_warnings.size() == 1);
    CHECK(manifest.physics_warnings.front().find("\"threads\" must be a whole number from 1 to 32") !=
          std::string::npos);
  }
}

TEST_CASE("the physics' threads go into game.json and come back, and the default takes them out") {
  constexpr int kEightThreads = 8;
  const std::filesystem::path game = game_saying(R"({"physics": {"layers": ["default", "player"], "threads": 2}})");
  GameSettings settings = read_game_settings(game);
  settings.physics_threads = kEightThreads;
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  const GameManifest saved = read_game_manifest(game);
  CHECK(saved.settings.physics_threads == kEightThreads);
  CHECK(saved.settings.collision_layers.count() == 2);  // (the rest of the section stays)

  settings.physics_threads = config::kDefaultPhysicsThreads;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  const std::string text = saved_text(game);
  CHECK(text.find("threads") == std::string::npos);
  CHECK(read_game_settings(game).physics_threads == config::kDefaultPhysicsThreads);
  CHECK(read_game_settings(game).collision_layers.count() == 2);
  std::filesystem::remove_all(game.parent_path());
}

TEST_CASE("a game that never said how many threads solve its physics is saved without saying it") {
  const std::filesystem::path game = game_saying(R"({"title": "Plain"})");
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, read_game_settings(game), error), error);
  const std::string text = saved_text(game);
  CHECK(text.find("physics") == std::string::npos);
  std::filesystem::remove_all(game.parent_path());
}

TEST_CASE("a physics section that is no object is left as it is when the threads are saved") {
  constexpr int kFourThreads = 4;
  const std::filesystem::path game = game_saying(R"({"physics": ["default", "player"]})");
  GameSettings settings = read_game_settings(game);
  settings.physics_threads = kFourThreads;
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  const std::string text = saved_text(game);
  CHECK(text.find("player") != std::string::npos);
  CHECK(text.find("threads") == std::string::npos);
  std::filesystem::remove_all(game.parent_path());
}

TEST_CASE("threads below the fewest are saved as the default, and threads above the most as the most") {
  constexpr int kNoThreads = 0;
  const std::filesystem::path game = game_saying(R"({"physics": {"threads": 2}})");
  GameSettings settings = read_game_settings(game);
  settings.physics_threads = kNoThreads;
  std::string error;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  CHECK(saved_text(game).find("threads") == std::string::npos);
  settings.physics_threads = config::kMaxPhysicsThreads + 1;
  REQUIRE_MESSAGE(write_game_settings(game, settings, error), error);
  CHECK(read_game_settings(game).physics_threads == config::kMaxPhysicsThreads);
  std::filesystem::remove_all(game.parent_path());
}

TEST_CASE("the interface is laid out for the game's own window, its height matched, unless game.json says") {
  const GameSettings nothing = read_game_settings(game_saying(""));
  CHECK(nothing.ui.size == SurfaceSize{config::kWindowWidth, config::kWindowHeight});
  CHECK(nothing.ui.match == UiMatch::Height);
  const GameSettings windowed = read_game_settings(game_saying(R"({"window_width": 800, "window_height": 450})"));
  CHECK(windowed.ui.size == SurfaceSize{kWidth, kHeight});
  const GameManifest said = read_game_manifest(game_saying(R"({"ui": {"reference": [1920, 1080], "match": "fit"}})"));
  CHECK(said.settings.ui.size == SurfaceSize{1920, 1080});
  CHECK(said.settings.ui.match == UiMatch::Fit);
  CHECK(said.ui_warnings.empty());
}

TEST_CASE("an interface reference or match that cannot be used is said, and keeps its default") {
  const GameManifest odd = read_game_manifest(game_saying(R"({"ui": {"reference": [1920], "match": "stretch"}})"));
  CHECK(odd.settings.ui.size == SurfaceSize{config::kWindowWidth, config::kWindowHeight});
  CHECK(odd.settings.ui.match == UiMatch::Height);
  CHECK(odd.ui_warnings.size() == 2);
  CHECK(read_game_manifest(game_saying(R"({"ui": {"reference": [10, 1080]}})")).ui_warnings.size() == 1);
  CHECK(read_game_manifest(game_saying(R"({"ui": "big"})")).ui_warnings.size() == 1);
}

TEST_CASE("a game's builds pack its files unless game.json says pack_files: false") {
  CHECK(read_game_settings(game_saying("")).pack_files);
  CHECK(read_game_settings(game_saying(R"({"pack_files": true})")).pack_files);
  const GameManifest mistyped = read_game_manifest(game_saying(R"({"pack_files": "no"})"));
  CHECK(mistyped.settings.pack_files);  // (only a boolean counts)
  CHECK(mistyped.pack_files_error.find("pack_files") != std::string::npos);
  CHECK(read_game_manifest(game_saying(R"({"pack_files": false})")).pack_files_error.empty());
  CHECK_FALSE(read_game_settings(game_saying(R"({"pack_files": false})")).pack_files);
}

TEST_CASE("redgem check says what is wrong with the rest of game.json, not only physics and network") {
  tools::CheckReport report;
  const std::filesystem::path game = game_saying(R"({"script_budget_ms": "soon", "id": "Not An Id!",
      "ui": {"match": "stretch"}, "navigation": {"cell_size": -1}})");
  tools::check_game_file(game, report);
  REQUIRE(report.errors.size() == 1);
  CHECK(report.errors[0].find("script_budget_ms") != std::string::npos);
  const auto warned = [&report](const std::string& word) {
    return std::any_of(report.warnings.begin(), report.warnings.end(),
                       [&word](const std::string& warning) { return warning.find(word) != std::string::npos; });
  };
  CHECK(warned("id must look like"));
  CHECK(warned("ui"));
  CHECK(warned("navigation"));

  tools::CheckReport fine;
  tools::check_game_file(game_saying(R"({"script_budget_ms": 2000, "id": "com.studio.coins"})"), fine);
  CHECK(fine.errors.empty());
  CHECK(fine.warnings.empty());
}

TEST_CASE("redgem check calls a pack_files that is no boolean an error") {
  tools::CheckReport report;
  tools::check_game_file(game_saying(R"({"pack_files": 0})"), report);
  REQUIRE(report.errors.size() == 1);
  CHECK(report.errors[0].find("pack_files must be true or false") != std::string::npos);
  tools::CheckReport fine;
  tools::check_game_file(game_saying(R"({"pack_files": false})"), fine);
  CHECK(fine.errors.empty());
}

TEST_CASE("game.json's network section says how far a machine is told of the others' objects") {
  const GameManifest ranged = read_game_manifest(game_saying(R"({"network": {"interest_radius": 60}})"));
  CHECK(ranged.settings.interest_radius == doctest::Approx(60.0f));
  CHECK(ranged.interest_radius_error.empty());
  CHECK(network_problems(ranged).empty());
  const GameManifest fractional = read_game_manifest(game_saying(R"({"network": {"interest_radius": 12.5}})"));
  CHECK(fractional.settings.interest_radius == doctest::Approx(12.5f));
  const GameManifest silent = read_game_manifest(game_saying("{}"));
  CHECK(silent.settings.interest_radius == 0.0f);  // every machine is told of every pose
  for (const char* json : {R"({"network": {"interest_radius": -1}})", R"({"network": {"interest_radius": 10001}})",
                           R"({"network": {"interest_radius": "far"}})"}) {
    const GameManifest refused = read_game_manifest(game_saying(json));
    CHECK(refused.settings.interest_radius == 0.0f);
    CHECK_FALSE(refused.interest_radius_error.empty());
    CHECK(network_problems(refused).size() == 1);
  }
}
