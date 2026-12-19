// The scene script's scenery (SceneScript#scenery) in the editor: its scattered copies drawn as the
// scene opens, before Play, still there after Stop, and laid again when the script changes.

#include <doctest/doctest.h>
#include <raylib.h>

#include <filesystem>
#include <string>

#include "core/config.hpp"
#include "core/files.hpp"
#include "editor/document/scene_document.hpp"
#include "editor/editor_app.hpp"
#include "editor/editor_config.hpp"
#include "editor/new_objects.hpp"
#include "project/editor_setup.hpp"
#include "scene/props.hpp"
#include "window_picture.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
namespace {
constexpr int kFrames = 5;          // let layout and swapped buffers settle
constexpr int kRestoreFrames = 60;  // at least an asset a frame: far more than this scene has
constexpr int kWindowWidth = 800;
constexpr int kWindowHeight = 600;
constexpr int kCaptureSide = 400;
constexpr std::size_t kCaptureBytes = 1024 * 1024;
constexpr int kColorMargin = 64;
constexpr int kVisiblePixels = 250;  // substantially more than a gizmo axis
constexpr std::size_t kCopies = 200;
constexpr std::size_t kFewCopies = 1;             // what the changed script asks for
constexpr float kGroundScale = 2.0f;              // of the 10 m plane: 20 m across
constexpr Vec3 kTemplateOut{0.0f, -50.0f, 0.0f};  // the template itself, out of sight under the ground
constexpr redgem::Color kGrey{0.5f, 0.5f, 0.5f, 1.0f};
constexpr redgem::Color kRed{1, 0, 0, 1};
constexpr const char* kScenery =
    "class MainScene < SceneScript\n"
    "  def scenery\n"
    "    Scatter.place('Tuft', count: %COUNT%, area: [Vector3[-8, -5, -8], Vector3[8, 5, 8]], ground: find!('Ground'), "
    "seed: 5, scale: 0.6)\n"
    "  end\n"
    "end\n";

void write_scenery(const std::filesystem::path& game, std::size_t count) {
  std::string code = kScenery;
  code.replace(code.find("%COUNT%"), std::string("%COUNT%").size(), std::to_string(count));
  std::string error;
  REQUIRE_MESSAGE(write_text_file(game / "scripts/main_scene.rb", code, error), error);
}

void add_sun(SceneDocument& scene) {
  // The editor's own sun, high in the sky: a level sun is red at sunset.
  const int sun = scene.add_light(LightType::Directional, "Sun", redgem::Color{1, 1, 1, 1}, 3);
  redgem::Transform pose;
  pose.rotation = new_objects::sun_rotation();
  scene.set_local(sun, pose);
}

// A grey ground with a collider, and a red cube to scatter over it (a template, out of sight).
std::filesystem::path game_files() {
  const auto game = redgem::test::temp_root() / "redgem_editor_scenery";
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game / "scripts");
  write_scenery(game, kCopies);
  auto scene = SceneDocument::create_empty(game / config::kSceneFileName);
  add_sun(scene);
  const int ground = scene.add_primitive(PrimitiveShape::Plane, "Ground", kGrey);
  redgem::Transform pose;
  pose.scale = Vec3::one() * kGroundScale;
  scene.set_local(ground, pose);
  scene.set_prop(ground, props::kCollider, std::string(props::kColliderMesh));
  const int tuft = scene.add_primitive(PrimitiveShape::Cube, "Tuft", kRed);
  scene.set_prop(tuft, props::kPrefab, true);
  redgem::Transform out;
  out.position = kTemplateOut;
  scene.set_local(tuft, out);
  std::string error;
  REQUIRE_MESSAGE(scene.save(error), error);
  return game;
}

void frames(EditorApp& app, int count = kFrames) {
  for (int i = 0; i < count; ++i) app.frame();
}

int red_pixels(EditorApp& app) {
  std::string error;
  const auto picture = app.capture_viewport(kCaptureSide, kCaptureBytes, error);
  REQUIRE_MESSAGE(picture.has_value(), error);
  Image image = LoadImageFromMemory(".png", picture->bytes.data(), static_cast<int>(picture->bytes.size()));
  REQUIRE(image.data != nullptr);
  int pixels = 0;
  for (int y = 0; y < image.height; ++y) {
    for (int x = 0; x < image.width; ++x) {
      const auto pixel = GetImageColor(image, x, y);
      if (pixel.r > pixel.g + kColorMargin && pixel.r > pixel.b + kColorMargin) ++pixels;
    }
  }
  UnloadImage(image);
  return pixels;
}

std::unique_ptr<EditorApp> opened(const std::filesystem::path& game) {
  auto options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  auto created = EditorApp::create(game, options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto app = std::move(std::get<std::unique_ptr<EditorApp>>(created));
  SetWindowSize(kWindowWidth, kWindowHeight);
  frames(*app);
  app->session().select_by_name("Ground");
  app->frame_selection();
  app->session().select(kNoObject);
  frames(*app);
  return app;
}

void stop_and_restore(EditorApp& app) {
  app.stop();
  for (int frame = 0; frame < kRestoreFrames && app.restoring_preview(); ++frame) app.frame();
  CHECK_FALSE(app.restoring_preview());
  frames(app);
}
}  // namespace

TEST_CASE("the scenery's copies show as the scene opens, through Play and after Stop, without being saved") {
  const auto game = game_files();
  auto app = opened(game);
  CHECK(app->session().scene().scattered().copies() == kCopies);
  CHECK(red_pixels(*app) > kVisiblePixels);
  CHECK(test::save_window_picture(std::filesystem::path(REDGEM_SCREENSHOT_DIR) / "editor/scenery_open.png"));
  app->play();
  frames(*app);
  REQUIRE(app->session().runtime() != nullptr);
  CHECK(app->session().runtime()->scene().scattered().copies() == kCopies);
  stop_and_restore(*app);
  CHECK(app->session().scene().scattered().copies() == kCopies);
  CHECK(red_pixels(*app) > kVisiblePixels);
  CHECK(test::save_window_picture(std::filesystem::path(REDGEM_SCREENSHOT_DIR) / "editor/scenery_after_stop.png"));
  CHECK_FALSE(app->session().document().dirty());
  std::string error;
  REQUIRE_MESSAGE(app->session().save(error), error);
  auto saved = SceneDocument::open(game / config::kSceneFileName);
  REQUIRE(std::holds_alternative<SceneDocument>(saved));
  const SceneDesc& file = std::get<SceneDocument>(saved).desc();
  CHECK(file.nodes.size() == app->session().document().desc().nodes.size());  // no copy saved as an object
  CHECK(file.meshes.size() == app->session().document().desc().meshes.size());
  std::filesystem::remove_all(game);
}

TEST_CASE("the scenery is laid again when its script changes") {
  const auto game = game_files();
  auto app = opened(game);
  REQUIRE(red_pixels(*app) > kVisiblePixels);
  write_scenery(game, kFewCopies);
  frames(*app, 2 * editor_config::kAssetScanFrames + kFrames);
  CHECK(app->session().scene().scattered().copies() <= kFewCopies);
  CHECK(red_pixels(*app) < kVisiblePixels);
  std::filesystem::remove_all(game);
}

TEST_CASE("an object added to the scene lays the scenery again, on the meshes it now has") {
  const auto game = game_files();
  auto app = opened(game);
  REQUIRE(app->session().scene().scattered().copies() == kCopies);
  const int tuft_mesh = app->session().scene().scattered().sets().front().mesh;
  app->session().create_primitive(PrimitiveShape::Sphere, kTemplateOut);
  frames(*app, 2 * editor_config::kAssetScanFrames + kFrames);
  REQUIRE(app->session().scene().scattered().copies() == kCopies);
  const int laid_mesh = app->session().scene().scattered().sets().front().mesh;
  CHECK(app->session().preview_desc().meshes[static_cast<std::size_t>(laid_mesh)].name ==
        app->session().preview_desc().meshes[static_cast<std::size_t>(tuft_mesh)].name);
  CHECK(red_pixels(*app) > kVisiblePixels);
  std::filesystem::remove_all(game);
}

TEST_CASE("objects added one right after another leave the scenery to be laid again") {
  const auto game = game_files();
  auto app = opened(game);
  REQUIRE(app->session().scene().scattered().copies() == kCopies);
  app->session().create_primitive(PrimitiveShape::Sphere, kTemplateOut);
  app->session().create_primitive(PrimitiveShape::Sphere, kTemplateOut);  // (before the first was caught up with)
  app->frame();  // (laid before this very picture: none is drawn without it)
  CHECK(app->session().scene().scattered().copies() == kCopies);
  CHECK(red_pixels(*app) > kVisiblePixels);
  std::filesystem::remove_all(game);
}
