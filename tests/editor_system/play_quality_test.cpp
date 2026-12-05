// The editor's Play draws the game at the quality its window would: the card's own unless the
// game or its scripts name one. The edited scene is drawn with all its level asks for.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "core/config.hpp"
#include "editor/document/scene_document.hpp"
#include "editor/editor_app.hpp"
#include "project/editor_setup.hpp"
#include "render/device_quality.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
namespace {

constexpr int kFrames = 3;
constexpr float kFovRadians = kPi / 3;

void frames(EditorApp& app) {
  for (int frame = 0; frame < kFrames; ++frame) app.frame();
}

// A game with a camera, and a game.json that says `manifest`.
std::filesystem::path game_files(const std::string& name, const std::string& manifest) {
  const auto game = redgem::test::temp_root() / name;
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game / config::kScriptsDirName);
  auto scene = SceneDocument::create_empty(game / config::kSceneFileName);
  scene.add_camera("Camera", kFovRadians);
  std::string error;
  REQUIRE_MESSAGE(scene.save(error), error);
  std::ofstream(game / "game.json") << manifest;
  return game;
}

std::unique_ptr<EditorApp> editor_on(const std::filesystem::path& game) {
  auto options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  auto created = EditorApp::create(game, options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<EditorApp>>(created));
}

void ruby(EditorApp& app, const std::string& code) {
  const auto result = app.session().runtime()->scripts().eval(code, "play_quality_test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
}

}  // namespace

TEST_CASE("Play draws at the card's quality, then at the one the game's scripts choose; editing draws everything") {
  const auto game = game_files("redgem_play_quality_editor", "{}");
  auto app = editor_on(game);
  frames(*app);
  CHECK(app->drawn_quality() == QualityCaps{});
  const QualityPreset card = device_quality(query_device_traits());
  app->play();
  frames(*app);
  CHECK(app->drawn_quality() == preset_caps(card));
  ruby(*app, "Settings.quality = :low");
  CHECK(app->drawn_quality() == preset_caps(QualityPreset::Low));
  app->stop();
  frames(*app);
  CHECK(app->drawn_quality() == QualityCaps{});
  std::filesystem::remove_all(game);
}

TEST_CASE("Play draws at the quality game.json names, whatever the card") {
  const auto game = game_files("redgem_play_named_quality_editor", R"({"quality": "medium"})");
  auto app = editor_on(game);
  app->play();
  frames(*app);
  CHECK(app->drawn_quality() == preset_caps(QualityPreset::Medium));
  app->stop();
  std::filesystem::remove_all(game);
}
