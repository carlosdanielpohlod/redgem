#include <doctest/doctest.h>
#include <raylib.h>

#include <filesystem>
#include <algorithm>
#include <string>

#include "core/config.hpp"
#include "editor/document/scene_document.hpp"
#include "editor/editor_app.hpp"
#include "editor/new_objects.hpp"
#include "editor/prefab_instances.hpp"
#include "editor/ui/project_folders.hpp"
#include "project/editor_setup.hpp"
#include "scene/props.hpp"
#include "window_picture.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
namespace {
constexpr int kFrames = 5;          // let layout and swapped buffers settle
constexpr int kRestoreFrames = 60;  // at least an asset a frame: far more than the few a prefab has
constexpr int kCaptureSide = 400;
constexpr std::size_t kCaptureBytes = 1024 * 1024;
constexpr int kColorMargin = 64;
constexpr int kVisiblePixels = 250;  // substantially more than a gizmo axis
constexpr float kSphereFill = 0.9f;  // a front-facing sphere leaves the corners of its bounding box empty
constexpr Vec3 kPlacement{0, 2, 0};
constexpr Vec3 kSourceOffset{2, 0, 0};
constexpr redgem::Color kRed{1, 0, 0, 1};
constexpr redgem::Color kBlue{0, 0, 1, 1};
constexpr double kHealth = 5.0;  // a property a placement gives itself

void source_file(const std::filesystem::path& game, PrimitiveShape shape, redgem::Color color) {
  auto source = SceneDocument::create_empty(game / "prefabs/shape.glb");
  const int root = source.add_empty("Source");
  source.set_prop(root, props::kPrefab, true);
  const int child = source.add_primitive(shape, "Inherited", color, root);
  redgem::Transform pose;
  pose.position = kSourceOffset;
  source.set_local(child, pose);
  std::string error;
  REQUIRE_MESSAGE(source.save(error), error);
}
std::filesystem::path game_files() {
  const auto game = redgem::test::temp_root() / "redgem_prefab_editor_window";
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game / "prefabs");
  source_file(game, PrimitiveShape::Cube, kRed);
  auto scene = SceneDocument::create_empty(game / config::kSceneFileName);
  // The editor's own sun, high in the sky: a level sun is red at sunset and turns blue things grey.
  const int sun = scene.add_light(LightType::Directional, "Sun", redgem::Color{1, 1, 1, 1}, 3);
  redgem::Transform sun_pose;
  sun_pose.rotation = new_objects::sun_rotation();
  scene.set_local(sun, sun_pose);
  const int camera = scene.add_camera("Camera", kPi / 3);
  redgem::Transform pose;
  pose.position = kPlacement + kSourceOffset + Vec3{0, 0, 6};
  scene.set_local(camera, pose);
  std::string error;
  REQUIRE_MESSAGE(scene.save(error), error);
  return game;
}
void frames(EditorApp& app) {
  for (int i = 0; i < kFrames; ++i) app.frame();
}
bool colored(::Color pixel, bool blue) {
  const int bright = blue ? pixel.b : pixel.r;
  const int other = blue ? pixel.r : pixel.b;
  return bright > other + kColorMargin && bright > pixel.g + kColorMargin;
}
struct Silhouette {
  int pixels = 0;
  int min_x = kCaptureSide;
  int min_y = kCaptureSide;
  int max_x = 0;
  int max_y = 0;
  float fill() const {
    return static_cast<float>(pixels) / static_cast<float>((max_x - min_x + 1) * (max_y - min_y + 1));
  }
};
Silhouette silhouette(EditorApp& app, bool blue) {
  std::string error;
  const auto picture = app.capture_viewport(kCaptureSide, kCaptureBytes, error);
  REQUIRE_MESSAGE(picture.has_value(), error);
  Image image = LoadImageFromMemory(".png", picture->bytes.data(), static_cast<int>(picture->bytes.size()));
  REQUIRE(image.data != nullptr);
  Silhouette result;
  for (int y = 0; y < image.height; ++y) {
    for (int x = 0; x < image.width; ++x) {
      if (!colored(GetImageColor(image, x, y), blue)) continue;
      ++result.pixels;
      result.min_x = std::min(result.min_x, x);
      result.max_x = std::max(result.max_x, x);
      result.min_y = std::min(result.min_y, y);
      result.max_y = std::max(result.max_y, y);
    }
  }
  UnloadImage(image);
  return result;
}
void picture(EditorApp& app, const std::string& name) {
  frames(app);
  CHECK(test::save_window_picture(std::filesystem::path(REDGEM_SCREENSHOT_DIR) / "editor" / (name + ".png")));
}
}  // namespace
TEST_CASE("prefabs render in the editor through selection play stop and same-count source replacements") {
  const auto game = game_files();
  EditorOptions options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  auto created = EditorApp::create(game, options);
  if (const auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto& app = *std::get<std::unique_ptr<EditorApp>>(created);
  auto& session = app.session();
  frames(app);
  app.panel_state().project.folder = ui::ProjectFolder::Prefabs;
  ui::PanelContext context{session, app.scripts(), app.files(), app.panel_state(), kPlacement};
  ui::project::info_of(ui::ProjectFolder::Prefabs).open(context, "shape.glb");
  const int placed = session.selection();
  REQUIRE(placed != kNoObject);
  CHECK(session.preview_generation() > 0);
  frames(app);
  session.select(placed);
  app.frame_selection();
  CHECK(app.camera().target().x == doctest::Approx(kSourceOffset.x));
  session.select(kNoObject);
  frames(app);
  CHECK(silhouette(app, false).pixels > kVisiblePixels);
  CHECK(app.pick_at(app.viewport_width() * kHalf, app.viewport_height() * kHalf) == placed);
  CHECK(session.selection() == placed);
  session.select(kNoObject);
  picture(app, "prefab_preview_cube");
  app.play();
  frames(app);
  CHECK(silhouette(app, false).pixels > kVisiblePixels);
  app.stop();
  frames(app);
  CHECK(silhouette(app, false).pixels > kVisiblePixels);
  source_file(game, PrimitiveShape::Sphere, kBlue);
  session.refresh_preview();
  frames(app);
  const auto sphere = silhouette(app, true);
  REQUIRE(sphere.pixels > kVisiblePixels);
  CHECK(sphere.fill() < kSphereFill);
  picture(app, "prefab_preview_sphere");
  session.select(placed);
  ui::PanelContext exported{session, app.scripts(), app.files(), app.panel_state(), kPlacement};
  REQUIRE(ui::save_prefab(exported, "saved_shape"));
  REQUIRE(exported.files_changed);
  app.rescan_files();
  CHECK(app.files().prefabs == std::vector<std::string>{"saved_shape.glb", "shape.glb"});
  session.delete_selection();
  ui::project::info_of(ui::ProjectFolder::Prefabs).open(exported, "saved_shape.glb");
  REQUIRE(session.selection() != kNoObject);
  session.select(kNoObject);
  frames(app);
  CHECK(silhouette(app, true).pixels > kVisiblePixels);
  app.play();
  frames(app);
  CHECK(silhouette(app, true).pixels > kVisiblePixels);
  app.stop();
  picture(app, "prefab_export_linked");
  std::string error;
  REQUIRE_MESSAGE(session.save(error), error);
  auto saved = SceneDocument::open(game / config::kSceneFileName);
  REQUIRE(std::holds_alternative<SceneDocument>(saved));
  CHECK(std::get<SceneDocument>(saved).desc().meshes.empty());
  std::filesystem::remove_all(game);
}
TEST_CASE("leaving Play gives the pointer back first, then sends the edited scene back while the editor draws") {
  const auto game = game_files();
  EditorOptions options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  auto created = EditorApp::create(game, options);
  if (const auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto& app = *std::get<std::unique_ptr<EditorApp>>(created);
  frames(app);
  ui::PanelContext context{app.session(), app.scripts(), app.files(), app.panel_state(), kPlacement};
  ui::project::info_of(ui::ProjectFolder::Prefabs).open(context, "shape.glb");  // the game expands it
  app.session().select(kNoObject);
  app.play();
  frames(app);
  DisableCursor();  // as a first-person game holds it
  app.stop();
  CHECK_FALSE(IsCursorHidden());   // before the first frame after Stop
  CHECK(app.restoring_preview());  // not sent back in one long frame
  for (int frame = 0; frame < kRestoreFrames && app.restoring_preview(); ++frame) app.frame();
  CHECK_FALSE(app.restoring_preview());
  frames(app);
  CHECK(silhouette(app, false).pixels > kVisiblePixels);
  std::filesystem::remove_all(game);
}
TEST_CASE("the Inspector's Prefab card shows a placement's overrides and reverts them") {
  const auto game = game_files();
  EditorOptions options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  auto created = EditorApp::create(game, options);
  if (const auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto& app = *std::get<std::unique_ptr<EditorApp>>(created);
  auto& session = app.session();
  std::string error;
  const int placed = session.place_prefab("prefabs/shape.glb", kPlacement, error);
  REQUIRE_MESSAGE(placed != kNoObject, error);
  prefabs::PartOverride lifted;
  lifted.position = kSourceOffset + Vec3{0, 1, 0};
  auto source = SceneDocument::open(game / "prefabs/shape.glb");
  REQUIRE(std::holds_alternative<SceneDocument>(source));
  const SceneDesc& parts = std::get<SceneDocument>(source).desc();
  const std::string part = parts.nodes[parts.find_node("Inherited")].stable_id;  // (its path: one level down)
  REQUIRE_MESSAGE(prefab_instances::set_override(session.document(), placed, part, lifted, error), error);
  session.document().set_prop(placed, "health", kHealth);
  REQUIRE(session.prefab_fields(placed, error).size() == 2);
  session.refresh_preview();
  session.select(placed);
  picture(app, "prefab_card_overrides");
  REQUIRE_MESSAGE(session.revert_prefab_field(placed, "", "", error), error);
  CHECK(session.prefab_fields(placed, error).empty());
  picture(app, "prefab_card_reverted");
  std::filesystem::remove_all(game);
}
