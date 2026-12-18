// The Menu panel edits how the game's menus look, writes game.json, undoes, and shows the edits in
// the game played, on the screen previewed.

#include <doctest/doctest.h>
#include <imgui.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "core/config.hpp"
#include "editor/document/scene_document.hpp"
#include "editor/editor_app.hpp"
#include "editor/editor_config.hpp"
#include "project/editor_setup.hpp"
#include "temp_dirs.hpp"
#include "window_picture.hpp"

using namespace redgem;
namespace {

constexpr int kFrames = 4;
constexpr float kFieldOfView = 1.0f;
const ThemePlace kButton{"", {"colors", "button"}};
const ThemePlace kPauseHover{"pause", {"colors", "hover"}};

void frames(EditorApp& app, int count = kFrames) {
  for (int frame = 0; frame < count; ++frame) app.frame();
}

std::filesystem::path menu_game() {
  const auto game = test::temp_root() / "redgem_menu_panel_editor";
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game / "scripts");
  auto scene = SceneDocument::create_empty(game / config::kSceneFileName);
  scene.add_camera("Camera", kFieldOfView);
  std::string error;
  REQUIRE_MESSAGE(scene.save(error), error);
  std::ofstream(game / "game.json") << R"({"title": "Menu Panel"})";
  return game;
}

nlohmann::json game_json(const std::filesystem::path& game) {
  std::ifstream file(game / "game.json");
  std::stringstream text;
  text << file.rdbuf();
  return nlohmann::json::parse(text.str());
}

// Whether the game played says `condition` (Ruby) holds.
bool game_says(EditorApp& app, const std::string& condition) {
  Engine* game = app.session().runtime();
  if (game == nullptr) return false;
  const auto result = game->scripts().eval("raise 'no' unless " + condition, "menu_panel_test.rb");
  return result.ok;
}

std::unique_ptr<EditorApp> open_editor(const std::filesystem::path& game) {
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<EditorApp>>(created));
}

// The Menu tab in front of the bottom panels (a tab behind them draws nothing).
void show_menu_panel(EditorApp& app) {
  frames(app);
  ImGui::SetWindowFocus(editor_config::kMenuThemeWindow);
  frames(app);
}

}  // namespace

TEST_CASE("the Menu panel writes the theme into game.json, and undoes it") {
  const auto game = menu_game();
  auto app = open_editor(game);
  show_menu_panel(*app);
  REQUIRE_MESSAGE(app->menu_preview().schema() != nullptr, app->menu_preview().error());
  app->menu_theme().set(kButton, "#203040");
  frames(*app);
  CHECK(game_json(game)["menu"]["theme"]["colors"]["button"] == "#203040");
  CHECK(game_json(game)["title"] == "Menu Panel");
  app->menu_theme().undo();
  frames(*app);
  CHECK_FALSE(game_json(game).contains("menu"));
  CHECK_FALSE(app->session().document().dirty());  // the scene is not what changed
  std::filesystem::remove_all(game);
}

TEST_CASE("a preview plays the game with a screen of its menu, which follows every change") {
  const auto game = menu_game();
  auto app = open_editor(game);
  show_menu_panel(*app);
  app->menu_theme().set(kButton, "#203040");
  app->panel_state().menu_theme.screen = "pause";  // a preview follows the screen edited
  app->preview_menu("pause");
  frames(*app, MenuPreview::kSettleFrames + kFrames);
  REQUIRE(app->session().runtime() != nullptr);
  CHECK_MESSAGE(app->menu_preview().error().empty(), app->menu_preview().error());
  CHECK(game_says(*app, "GameMenu.instance.screen == :pause"));
  CHECK(game_says(*app, "GameMenu.instance.theme_of(:pause)[:colors, :button] == [32, 48, 64]"));
  app->menu_theme().set(kPauseHover, "gold");
  frames(*app);
  CHECK(game_says(*app, "GameMenu.instance.theme_of(:pause)[:colors, :hover] == :gold"));
  CHECK(test::save_window_picture(std::filesystem::path(REDGEM_SCREENSHOT_DIR) / "editor/menu_panel.png"));
  app->stop();
  frames(*app);
  CHECK(app->menu_preview().screen().empty());
  std::filesystem::remove_all(game);
}
