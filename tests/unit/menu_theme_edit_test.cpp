// The Menu panel's edits of game.json's "menu" section (editor/menu_theme_edit.hpp), and what it
// reads of the keys the engine's theme has (theme_schema_from).

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

#include "editor/menu_preview.hpp"
#include "editor/menu_theme_edit.hpp"
#include "temp_dirs.hpp"

using namespace redgem;

namespace {

constexpr const char* kGameJson = R"({"title": "Coin Rush", "menu": {"theme": {"colors": {"button": "dark"}}}})";

std::filesystem::path game_with_menu(const char* name) {
  const auto game = test::temp_root() / name;
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game);
  std::ofstream(game / "game.json") << kGameJson;
  return game;
}

nlohmann::json written(const std::filesystem::path& game) {
  std::ifstream file(game / "game.json");
  std::stringstream text;
  text << file.rdbuf();
  return nlohmann::json::parse(text.str());
}

const ThemePlace kButton{"", {"colors", "button"}};
const ThemePlace kTitleHover{"title", {"colors", "hover"}};

}  // namespace

TEST_CASE("the menus' theme and a screen's own are edited key by key, each change a step to undo") {
  const auto game = game_with_menu("redgem_menu_theme_edit_steps");
  MenuThemeEdit edit(game);
  CHECK(*edit.value_at(kButton) == "dark");
  CHECK(edit.value_at(kTitleHover) == nullptr);
  edit.set(kButton, "#203040");
  edit.set(kTitleHover, "gold");
  CHECK(edit.menu()["screens"]["title"]["colors"]["hover"] == "gold");
  CHECK(edit.screens() == std::vector<std::string>{"title"});
  edit.undo();
  CHECK(edit.value_at(kTitleHover) == nullptr);
  CHECK(*edit.value_at(kButton) == "#203040");
  edit.redo();
  CHECK(*edit.value_at(kTitleHover) == "gold");
  std::filesystem::remove_all(game);
}

TEST_CASE("a drag of one key is one step, until it is let go") {
  const auto game = game_with_menu("redgem_menu_theme_edit_drag");
  MenuThemeEdit edit(game);
  const ThemePlace height{"", {"button", "height"}};
  for (const int value : {50, 52, 54}) edit.set(height, value, true);
  edit.end_gesture();
  edit.set(height, 60, true);
  edit.undo();
  CHECK(*edit.value_at(height) == 54);
  edit.undo();
  CHECK(edit.value_at(height) == nullptr);
  std::filesystem::remove_all(game);
}

TEST_CASE("a key taken away goes back to the layer under it, and empty sections go with it") {
  const auto game = game_with_menu("redgem_menu_theme_edit_clear");
  MenuThemeEdit edit(game);
  edit.set(kTitleHover, "gold");
  edit.clear(kTitleHover);
  CHECK_FALSE(edit.menu().contains("screens"));
  edit.clear(kButton);
  CHECK(edit.menu().empty());
  edit.undo();
  CHECK(*edit.value_at(kButton) == "dark");
  std::filesystem::remove_all(game);
}

TEST_CASE("the section is written into game.json, keeping what else the file holds") {
  const auto game = game_with_menu("redgem_menu_theme_edit_save");
  MenuThemeEdit edit(game);
  edit.set(kButton, "#203040");
  CHECK(edit.unsaved());
  std::string error;
  REQUIRE_MESSAGE(edit.save(error), error);
  CHECK_FALSE(edit.unsaved());
  CHECK(written(game)["title"] == "Coin Rush");
  CHECK(written(game)["menu"]["theme"]["colors"]["button"] == "#203040");
  edit.clear(kButton);
  REQUIRE(edit.save(error));
  CHECK_FALSE(written(game).contains("menu"));
  std::filesystem::remove_all(game);
}

TEST_CASE("a game.json that is no JSON object now is not written over, nor tried again until the next change") {
  const auto game = game_with_menu("redgem_menu_theme_edit_broken");
  MenuThemeEdit edit(game);
  edit.set(kButton, "#203040");
  constexpr const char* kHalfTyped = R"({"title": "Coin Rush",)";
  std::ofstream(game / "game.json") << kHalfTyped;
  std::string error;
  CHECK_FALSE(edit.save(error));
  CHECK_FALSE(error.empty());
  CHECK(edit.save_error() == error);
  {  // (closed before the folder is removed: Windows removes no file that is open)
    std::ifstream file(game / "game.json");
    CHECK(std::string(std::istreambuf_iterator<char>(file), {}) == kHalfTyped);
  }
  CHECK(edit.unsaved());
  CHECK_FALSE(edit.save_due());  // (not every frame)
  edit.set(kButton, "#405060");
  CHECK(edit.save_due());
  std::filesystem::remove_all(game);
}

TEST_CASE("a key under a section that is no object is not set, and the section stays") {
  const auto game = test::temp_root() / "redgem_menu_theme_edit_not_object";
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game);
  std::ofstream(game / "game.json") << R"({"menu": {"screens": {"title": "dark"}}})";
  MenuThemeEdit edit(game);
  CHECK_FALSE(edit.set(kTitleHover, "gold"));
  CHECK(edit.menu()["screens"]["title"] == "dark");
  CHECK_FALSE(edit.can_undo());
  CHECK(edit.set(kButton, "red"));
  std::filesystem::remove_all(game);
}

TEST_CASE("game.json written by someone else is read again, unless changes wait to be written") {
  const auto game = game_with_menu("redgem_menu_theme_edit_reload");
  MenuThemeEdit edit(game);
  CHECK_FALSE(edit.reload_if_changed());
  std::ofstream(game / "game.json") << R"({"menu": {"theme": {"colors": {"button": "red"}}}})";
  std::filesystem::last_write_time(game / "game.json",
                                   std::filesystem::last_write_time(game / "game.json") + std::chrono::seconds(1));
  edit.set(kTitleHover, "gold");
  CHECK_FALSE(edit.reload_if_changed());  // the edit waits to be written: the panel's wins
  edit.undo();
  std::string error;
  REQUIRE(edit.save(error));
  std::ofstream(game / "game.json") << R"({"menu": {"theme": {"colors": {"button": "red"}}}})";
  std::filesystem::last_write_time(game / "game.json",
                                   std::filesystem::last_write_time(game / "game.json") + std::chrono::seconds(2));
  CHECK(edit.reload_if_changed());
  CHECK(*edit.value_at(kButton) == "red");
  CHECK_FALSE(edit.can_undo());
  std::filesystem::remove_all(game);
}

TEST_CASE("the theme's keys are read as the engine tells them") {
  const auto json = MenuJson::parse(R"({
    "keys": [{"name": "font", "kind": "font", "optional": true},
             {"name": "layout", "keys": [{"name": "align", "kind": "enum", "names": ["left", "center", "right"]}]}],
    "defaults": {"layout": {"align": "center"}}, "colors": {"gold": [255, 203, 0]},
    "option_ids": ["play", "quit"], "screens": ["title", "pause"]})");
  const ThemeSchema schema = theme_schema_from(json);
  REQUIRE(schema.keys.size() == 2);
  CHECK(schema.keys[0].optional);
  CHECK_FALSE(schema.keys[0].section());
  REQUIRE(schema.keys[1].section());
  CHECK(schema.keys[1].keys[0].names == std::vector<std::string>{"left", "center", "right"});
  CHECK(schema.defaults["layout"]["align"] == "center");
  CHECK(schema.option_ids == std::vector<std::string>{"play", "quit"});
  CHECK(schema.screens == std::vector<std::string>{"title", "pause"});
}
