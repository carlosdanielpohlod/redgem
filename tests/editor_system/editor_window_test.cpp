// System test: opens the real editor window on a copy of the platformer and drives it.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <future>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>
#include <raylib.h>
#include <imgui_internal.h>

#include "app/bundled_game.hpp"
#include "core/game_files.hpp"
#include "app/game_settings.hpp"
#include "core/files.hpp"
#include "core/platform.hpp"
#include "project/editor_setup.hpp"
#include "project/game_build.hpp"
#include "project/game_shipping.hpp"
#include "project/game_templates.hpp"
#include "project/recent_games.hpp"
#include "core/config.hpp"
#include "scene/ground/splat_map.hpp"
#include "scene/props.hpp"
#include "physics/joint_config.hpp"
#include "editor/editor_app.hpp"
#include "editor/ui/dpi.hpp"
#include "project/project_hub.hpp"
#include "editor/editor_config.hpp"
#include "editor/object_clipboard.hpp"
#include "editor/scripts/script_files.hpp"
#include "editor/ui/code_colors.hpp"
#include "editor/ui/panels.hpp"
#include "scene/gltf/gltf_loader.hpp"
#include "editor/ui/labels.hpp"
#include "window_mouse.hpp"
#include "frame_wait_clock.hpp"
#include "window_picture.hpp"
#include "project/editor_bridge.hpp"
#include "project/editor_bridge_wire.hpp"
#include "project/editor_live_tools.hpp"
#include "project/editor_bridge_run.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::save_window_picture;

namespace {

constexpr int kWarmupFrames = 10;
constexpr int kFrameFrames = 5;
constexpr int kPictureFrames = 3;  // more than the buffers a window swaps between
constexpr int kPlayFrames = 90;
constexpr float kLift = 3.0f;
constexpr float kTolerance = 1e-3f;
constexpr float kViewportCenter = 0.5f;
constexpr float kMinSpin = 1.0f;  // degrees
constexpr const char* kHierarchyWindowName = editor_config::kHierarchyWindow;

std::filesystem::path screenshot(const std::string& name) {
  return std::filesystem::path(REDGEM_SCREENSHOT_DIR) / "editor" / (name + ".png");
}

std::filesystem::path copy_game() {
  const std::filesystem::path dir = redgem::test::temp_root() / "redgem_editor_window";
  std::filesystem::remove_all(dir);
  std::filesystem::copy(REDGEM_PLATFORMER_DIR, dir, std::filesystem::copy_options::recursive);
  return dir;
}

// Every frame counts as one fixed step, however long the machine took to draw it.
EditorOptions even_pace() {
  EditorOptions options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  return options;
}

void run(EditorApp& app, int frames) {
  for (int i = 0; i < frames; ++i) app.frame();
}

// Writes a picture of the window (an editor's or the hub's) for whoever looks at the run afterwards.
// The window is read after its frame was shown, from the buffer it draws the next one into: that
// holds one of the last few frames, so as many equal ones are drawn first.
template <typename Window>
void take_picture(Window& window, const std::filesystem::path& file) {
  for (int i = 0; i < kPictureFrames; ++i) window.frame();
  CHECK(save_window_picture(file));
}

// The unsaved-changes dialog: its id, and its buttons left to right.
constexpr const char* kUnsavedDialog = "###unsaved_changes";
enum class UnsavedChoice { Save, Discard, Cancel };
constexpr int kClickFrames = 3;      // frames for the mouse to get somewhere, press and let go
constexpr float kIntoButton = 4.0f;  // pixels past a button's left edge where it is clicked

// Clicks the left mouse button at a point of the window, as ImGui hears the mouse.
void click_at(EditorApp& app, ImVec2 point) {
  redgem::test::move_window_mouse(point.x, point.y);  // what the interface's backend reads
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(point.x, point.y);
  run(app, kClickFrames);
  io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
  run(app, kClickFrames);
  io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
  run(app, kClickFrames);
}

// Where a button of the open unsaved-changes dialog is: its buttons are the dialog's last row.
ImVec2 unsaved_choice_point(UnsavedChoice choice) {
  const ImGuiWindow* dialog = ImGui::FindWindowByName(kUnsavedDialog);
  REQUIRE(dialog != nullptr);
  const ImGuiStyle& style = ImGui::GetStyle();
  const char* labels[] = {ui::save_label(), ui::discard_label(), ui::cancel_label()};
  float x = dialog->Pos.x + style.WindowPadding.x;
  for (int i = 0; i < static_cast<int>(choice); ++i) {
    x += ImGui::CalcTextSize(labels[i]).x + style.FramePadding.x * 2.0f + style.ItemSpacing.x;
  }
  const float y = dialog->Pos.y + dialog->Size.y - style.WindowPadding.y - ImGui::GetFrameHeight() * 0.5f;
  return {x + kIntoButton, y};
}

void choose(EditorApp& app, UnsavedChoice choice) { click_at(app, unsaved_choice_point(choice)); }

// A regex, which the script had none of (in a block never called: the game Ruby has no Regexp).
constexpr const char* kTypedCode = "MATCHER = -> { /spin/i }";
constexpr const char* kCodeBoxId = "##code";  // the script tab's text box (its child window's name has it)

// The text box of a file's script tab: the child window it draws its code in.
const ImGuiWindow* code_box_of(const std::string& file) {
  const ImGuiWindow* tab = ImGui::FindWindowByName(ui::script_window_name(file).c_str());
  REQUIRE(tab != nullptr);
  for (const ImGuiWindow* child : tab->DC.ChildWindows) {
    if (std::string(child->Name).find(kCodeBoxId) != std::string::npos) return child;
  }
  FAIL("the script tab has no text box");
  return nullptr;
}

// Whether the script tab of a file drew some of its code in a color.
bool code_drawn_in(const std::string& file, const ImVec4& color) {
  const ImU32 wanted = ImGui::GetColorU32(color);
  for (const ImDrawVert& vertex : code_box_of(file)->DrawList->VtxBuffer) {
    if (vertex.col == wanted) return true;
  }
  return false;
}

int node_count_of(const std::filesystem::path& file) {
  const LoadResult loaded = load_gltf_scene(file.string());
  REQUIRE(loaded.ok);
  return static_cast<int>(loaded.scene.nodes.size());
}

bool has(const std::vector<std::string>& names, const std::string& name) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

float y_of(EditorSession& session, const std::string& name) {
  const ObjectId id = session.scene().find(name);
  REQUIRE(id != kNoObject);
  return session.scene().world_transform(id).position.y;
}

}  // namespace

TEST_CASE("the editor opens, edits, plays, stops and saves a game") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());  // the game advances the same on any machine
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);
  take_picture(app, screenshot("editor_open"));

  // Edit like the inspector does: lift the crate one undo step.
  session.select_by_name("Crate1");
  REQUIRE(session.selection() != kNoObject);
  const float original_y = y_of(session, "Crate1");
  redgem::Transform lifted = session.document().node(session.selection()).local;
  lifted.position.y += kLift;
  session.document().set_local(session.selection(), lifted);
  session.refresh_preview();
  run(app, kFrameFrames);
  CHECK(y_of(session, "Crate1") == doctest::Approx(original_y + kLift));
  take_picture(app, screenshot("editor_edited"));

  // Play: physics drops the lifted crate. Stop: back to the edited scene.
  app.play();
  REQUIRE(session.play_state() == PlayState::Playing);
  run(app, kPlayFrames);
  take_picture(app, screenshot("editor_playing"));
  CHECK(y_of(session, "Crate1") < original_y + kLift - kTolerance);
  app.stop();
  CHECK(session.play_state() == PlayState::Editing);
  CHECK(y_of(session, "Crate1") == doctest::Approx(original_y + kLift));

  // Save, then the file on disk has the edit.
  app.save();
  CHECK_FALSE(session.document().dirty());
  const LoadResult saved = load_gltf_scene((game / "scene.glb").string());
  REQUIRE(saved.ok);
  const int crate = saved.scene.find_node("Crate1");
  REQUIRE(crate != kNoIndex);
  CHECK(saved.scene.nodes[crate].local.position.y == doctest::Approx(original_y + kLift));

  // Undo goes back to the original position.
  session.undo();
  CHECK(y_of(session, "Crate1") == doctest::Approx(original_y));
  run(app, kFrameFrames);

  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

// The middle of a toolbar button of the play controls centered in it: Play / Stop, Pause, Fullscreen.
enum class PlayControl { PlayStop, Pause, Fullscreen };
ImVec2 play_control_point(PlayControl control) {
  constexpr const char* kToolbar = "##toolbar";
  constexpr int kPlayControls = 3;
  const ImGuiWindow* toolbar = ImGui::FindWindowByName(kToolbar);
  REQUIRE(toolbar != nullptr);
  const float button = ImGui::GetFrameHeight() * editor_config::kIconButtonWidth;
  const float spacing = ImGui::GetStyle().ItemSpacing.x;
  const float group = button * kPlayControls + spacing * (kPlayControls - 1);
  const float available = toolbar->ContentRegionRect.Max.x - toolbar->Pos.x;
  const float left = toolbar->Pos.x + (available - group) * kHalf + (button + spacing) * static_cast<int>(control);
  return {left + button * kHalf, toolbar->Pos.y + toolbar->Size.y * kHalf};
}

ImVec2 play_button_point() { return play_control_point(PlayControl::PlayStop); }

// The left button pressed at a point and let go, the last frame run being the one that hears it let go.
void press_and_let_go(EditorApp& app, ImVec2 point) {
  redgem::test::move_window_mouse(point.x, point.y);
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(point.x, point.y);
  run(app, kClickFrames);
  io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
  run(app, kClickFrames);
  io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
  app.frame();
}

TEST_CASE("the toolbar's Play button says the game starts, starts it, and clicking it again stops it") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  press_and_let_go(app, play_button_point());
  CHECK(app.session().play_state() == PlayState::Editing);  // the click's frame shows the note only
  CHECK(app.busy_note());
  app.frame();
  CHECK(app.session().play_state() == PlayState::Playing);
  click_at(app, play_button_point());
  CHECK(app.session().play_state() == PlayState::Editing);
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

TEST_CASE("the toolbar's Fullscreen button makes Play show the game alone, until it stops") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  const float docked_width = app.viewport_width();
  const int window_width = GetScreenWidth();

  click_at(app, play_control_point(PlayControl::Fullscreen));
  REQUIRE(app.preferences().play_fullscreen);
  CHECK(read_editor_preferences(editor_preferences_file()).play_fullscreen);  // kept for next time
  CHECK_FALSE(app.game_fills_screen());                                       // only while the game runs
  app.play();
  run(app, kFrameFrames);
  CHECK(app.game_fills_screen());
  CHECK(app.viewport_width() == doctest::Approx(ImGui::GetMainViewport()->Size.x));
  CHECK(app.viewport_width() > docked_width);
  const ImGuiWindow* hierarchy = ImGui::FindWindowByName(kHierarchyWindowName);
  CHECK((hierarchy == nullptr || !hierarchy->Active));
  take_picture(app, screenshot("editor_play_fullscreen"));

  app.stop();
  run(app, kFrameFrames);
  CHECK_FALSE(app.game_fills_screen());
  CHECK(GetScreenWidth() == window_width);
  take_picture(app, screenshot("editor_after_fullscreen"));
  CHECK(app.viewport_width() == doctest::Approx(docked_width));
  app.set_play_fullscreen(false);  // (the next tests' editors play docked)
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

TEST_CASE("Play and opening a scene show a note for a frame before the editor is held up") {
  constexpr const char* kSecondScene = "level_two";
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  app.play_after_note();
  REQUIRE(app.busy_note());
  CHECK(app.busy_note()->find("Starting") != std::string::npos);
  app.frame();  // draws the note
  CHECK(session.play_state() == PlayState::Editing);
  app.frame();  // then starts the game
  CHECK(session.play_state() == PlayState::Playing);
  CHECK_FALSE(app.busy_note());
  app.stop();

  REQUIRE(app.new_scene(kSecondScene));
  app.open_scene_after_note(config::kMainSceneName);
  REQUIRE(app.busy_note());
  CHECK(app.busy_note()->find(config::kMainSceneName) != std::string::npos);
  app.frame();
  CHECK(session.scene_name() == kSecondScene);
  app.frame();
  CHECK(session.scene_name() == config::kMainSceneName);
  CHECK_FALSE(app.busy_note());

  app.open_scene_after_note(config::kMainSceneName);  // open already: nothing to say
  CHECK_FALSE(app.busy_note());

  // A note that stays (its command asks again each time it runs), for whoever looks at the picture.
  std::function<void()> again = [&app, &again] { app.run_after_note("Starting the game...", again); };
  again();
  take_picture(app, screenshot("editor_busy_note"));
  CHECK(app.busy_note());
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

TEST_CASE("clicking an object in the viewport selects it") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  session.select_by_name("Coin1");
  app.frame_selection();
  session.select(kNoObject);
  run(app, kFrameFrames);
  // The framed object sits at the center of the viewport.
  const ObjectId picked = app.pick_at(app.viewport_width() * kViewportCenter, app.viewport_height() * kViewportCenter);
  REQUIRE(picked != kNoObject);
  CHECK(session.document().node(picked).name == "Coin1");
  CHECK(session.selection() == picked);
  take_picture(app, screenshot("editor_picked"));
  std::filesystem::remove_all(game);
}

TEST_CASE("a new Ruby script is written in the Script panel and runs on Play") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  std::string error;
  const auto file = create_script(app.scripts().scripts_dir(), "spin_tree", error);
  REQUIRE_MESSAGE(file.has_value(), error);
  ScriptEditor* editor = app.scripts().open(*file, error);
  REQUIRE(editor != nullptr);
  editor->text() =
      "# Turns the tree it is attached to.\n"
      "class SpinTree < Behaviour\n"
      "  DEGREES_PER_SECOND = 90.0\n"
      "  def update(dt)\n"
      "    @label = \"#{DEGREES_PER_SECOND} degrees a second\"\n"
      "    @axis = :y\n"
      "    transform.rotate(Vector3.new(0, DEGREES_PER_SECOND * dt, 0))\n"
      "  end\n"
      "end\n";
  session.select_by_name("Tree1");
  session.document().set_prop(session.selection(), "script", *file);
  session.refresh_preview();
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_script_panel"));
  for (const RubyTokenKind kind :
       {RubyTokenKind::Keyword, RubyTokenKind::String, RubyTokenKind::Interpolation, RubyTokenKind::Comment,
        RubyTokenKind::Symbol, RubyTokenKind::Number, RubyTokenKind::Constant, RubyTokenKind::Variable}) {
    INFO("token kind ", static_cast<int>(kind));
    CHECK(code_drawn_in(*file, ui::code_color(kind)));
  }

  // Typed into the tab (a click in it puts the cursor after the last line), new code is colored too.
  const ImGuiWindow* box = code_box_of(*file);
  click_at(app, ImVec2(box->Pos.x + box->Size.x * kHalf, box->Pos.y + box->Size.y * kHalf));
  ImGui::GetIO().AddInputCharactersUTF8(kTypedCode);
  run(app, kFrameFrames);
  CHECK(editor->text().find(kTypedCode) != std::string::npos);
  take_picture(app, screenshot("editor_script_typed"));
  CHECK(code_drawn_in(*file, ui::code_color(RubyTokenKind::Regex)));

  // The Console's jump opens the same tab and places the caret at the source line.
  REQUIRE(app.scripts().open_at(editor->path(), 1, error));
  run(app, kFrameFrames);
  CHECK(editor->line_request() == 0);
  constexpr const char* kJumpMarker = "# Jumped to source";
  ImGui::GetIO().AddInputCharactersUTF8(kJumpMarker);
  run(app, kFrameFrames);
  CHECK(editor->text().rfind(kJumpMarker, 0) == 0);
  take_picture(app, screenshot("editor_script_source_jump"));

  app.play();  // saves the open script first
  CHECK_FALSE(editor->modified());
  CHECK(editor->syntax_error().empty());
  run(app, kPlayFrames);
  const ObjectId tree = session.scene().find("Tree1");
  const Vec3 euler = quat_to_euler_degrees(session.scene().world_transform(tree).rotation);
  CHECK(std::fabs(euler.y) > kMinSpin);
  app.stop();
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

namespace {

// The program a build for this system made in `out`: beside the game's folder, or on a Mac
// inside the game's app.
std::filesystem::path built_program_in(const std::filesystem::path& out, const std::filesystem::path& game) {
  const std::string program = executable_name(game);
  if (!platform::is_mac()) return out / program;
  return out / mac_app_folder(read_game_settings(game).title, program) / kMacContentsFolder / kMacProgramFolder /
         program;
}

}  // namespace

TEST_CASE("a game is built up in the editor: new objects, an imported model, materials, then a standalone build") {
  constexpr Vec3 kGlow{3.0f, 0.4f, 0.1f};
  constexpr float kMetal = 1.0f;
  const std::filesystem::path game = copy_game();
  const std::filesystem::path models = game / config::kModelsDirName;
  std::filesystem::create_directories(models);
  std::filesystem::copy_file(std::filesystem::path(REDGEM_FIXTURES_DIR) / "hierarchy.glb", models / "tower.glb");
  std::string error;
  // The model comes with a script property (spinner.rb): the game provides that script.
  REQUIRE(create_script(game / config::kScriptsDirName, "spinner", error).has_value());
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);
  REQUIRE(app.files().models == std::vector<std::string>{"tower.glb"});

  // GameObject > 3D Object > Sphere, then a glowing metal material in the Inspector.
  const ObjectId sphere = session.create_primitive(PrimitiveShape::Sphere, app.spawn_point());
  REQUIRE(sphere != kNoObject);
  SceneDocument& doc = session.document();
  MaterialDesc material = doc.material(doc.material_of(sphere));
  material.emissive = kGlow;
  material.metallic = kMetal;
  doc.set_material(doc.material_of(sphere), material);
  session.attach_script(sphere, "coin.rb");
  session.create_light(LightType::Point, app.spawn_point());
  const ObjectId tower = session.import_model(models / "tower.glb", app.spawn_point(), error);
  REQUIRE_MESSAGE(tower != kNoObject, error);
  session.select(sphere);
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_created"));

  // Plays with the new objects, then builds a copy that runs on its own.
  app.play();
  run(app, kFrameFrames);
  CHECK(session.scene().find("Sphere") != kNoObject);
  app.stop();
  const auto build = app.build();
  REQUIRE(build.has_value());
  CHECK_FALSE(session.document().dirty());  // building saves first
  // What it built is the player under the game's name: not this program, which is the editor.
  // (On a Mac it is inside the game's app, whose signing rewrites the program's own signature.)
  const std::filesystem::path built_program = built_program_in(*build, game);
  REQUIRE(std::filesystem::exists(built_program));
  if (!platform::is_mac()) {
    CHECK(std::filesystem::file_size(built_program) == std::filesystem::file_size(REDGEM_PLAYER_FILE));
  }
  CHECK(std::filesystem::file_size(built_program) != std::filesystem::file_size(platform::executable_path()));
  // (The build packs the game's files: its scene is read out of the archive, mounted as the player would.)
  std::string open_error;
  const auto built_game = open_bundled_game(built_program, open_error);
  REQUIRE_MESSAGE(built_game.has_value(), open_error);
  const LoadResult built = load_gltf_scene((*built_game / "scene.glb").string());
  game_files::unmount();
  REQUIRE(built.ok);
  CHECK(built.scene.find_node("Sphere") != kNoIndex);
  CHECK(built.scene.find_node("tower") != kNoIndex);
  CHECK(app.console().error_count() == 0);

  // File > Open Game goes back to the hub once nothing is unsaved.
  app.request_exit(EditorExit::OpenHub);
  CHECK(app.finished());
  CHECK(app.exit_action() == EditorExit::OpenHub);
  std::filesystem::remove_all(*build);
  std::filesystem::remove_all(game);
}

TEST_CASE("files dropped on the editor become the game's models and sounds, and new ground comes with the brush on") {
  const std::filesystem::path game = copy_game();
  const std::filesystem::path desk = redgem::test::temp_root() / "redgem_editor_desk";
  std::filesystem::remove_all(desk);
  std::filesystem::create_directories(desk);
  std::filesystem::copy_file(std::filesystem::path(REDGEM_FIXTURES_DIR) / "hierarchy.glb", desk / "tower.glb");
  std::string error;
  REQUIRE(write_text_file(desk / "ding.wav", "a sound, as far as the desk is concerned", error));
  REQUIRE(write_text_file(desk / "notes.txt", "not for a game", error));
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  REQUIRE(app.files().models.empty());

  app.add_files({desk / "tower.glb", desk / "ding.wav", desk / "notes.txt"});
  CHECK(app.files().models == std::vector<std::string>{"tower.glb"});
  CHECK(std::filesystem::exists(game / config::kSoundsDirName / "ding.wav"));
  CHECK(app.panel_state().project.folder == ui::ProjectFolder::Models);  // where the model now shows
  const auto warned = [&app](const std::string& text) {
    const auto& entries = app.console().entries();
    return std::any_of(entries.begin(), entries.end(), [&text](const ConsoleEntry& entry) {
      return entry.level == log::Level::Warning && entry.message.find(text) != std::string::npos;
    });
  };
  CHECK(warned("notes.txt"));  // left out, and said so
  // The model is in the game's folder now: the create menu adds it to the scene from there.
  ui::PanelContext context{app.session(), app.scripts(), app.files(), app.panel_state(), app.spawn_point()};
  context.terrain = &app.terrain_tool();
  CHECK(ui::import_model(app.session(), "tower.glb", app.spawn_point()) != kNoObject);

  // GameObject > Terrain: the ground is selected and the brush is on, so dragging shapes it at once.
  CHECK_FALSE(app.terrain_tool().sculpting);
  const ObjectId terrain = ui::create_terrain(context);
  REQUIRE(terrain != kNoObject);
  CHECK(app.session().selection() == terrain);
  CHECK(app.terrain_tool().sculpting);
  run(app, kFrameFrames);
  std::filesystem::remove_all(desk);
  std::filesystem::remove_all(game);
}

TEST_CASE("leaving with unsaved edits asks first") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  app.session().create_empty(app.spawn_point());
  app.request_exit(EditorExit::OpenHub);
  CHECK_FALSE(app.finished());
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_unsaved_dialog"));
  CHECK_FALSE(app.finished());  // waits for Save / Discard / Cancel
  std::filesystem::remove_all(game);
}

TEST_CASE("another game opens with panels that remember nothing of the last one") {
  const std::filesystem::path game = copy_game();
  {
    auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
    if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
    EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
    run(app, kWarmupFrames);
    // What a user leaves behind: errors hidden in the Console, a search in the Hierarchy, the
    // Project panel on another folder, a name half typed.
    ui::PanelState& state = app.panel_state();
    state.console.filters.errors = false;
    state.console.filters.info = false;
    state.hierarchy.filter = "Coin";
    state.project.folder = ui::ProjectFolder::Sounds;
    state.inspector.new_property_key = "spe";
    run(app, kFrameFrames);
    CHECK_FALSE(app.panel_state().console.filters.shows(log::Level::Error));
  }
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  const ui::PanelState& state = app.panel_state();
  for (const log::Level level : {log::Level::Info, log::Level::Warning, log::Level::Error}) {
    CHECK(state.console.filters.shows(level));
  }
  CHECK(state.hierarchy.filter.empty());
  CHECK(state.project.folder == ui::ProjectFolder::Scripts);
  CHECK(state.inspector.new_property_key.empty());
  std::filesystem::remove_all(game);
}

TEST_CASE("the project hub creates a game from a template and lists it next time") {
  const std::filesystem::path root = redgem::test::temp_root() / "redgem_hub";
  std::filesystem::remove_all(root);
  const ProjectHub::Options options{root / "games", root / "recent.json"};
  {
    ProjectHub hub(options);
    for (int i = 0; i < kWarmupFrames; ++i) hub.frame();
    take_picture(hub, screenshot("hub_empty"));
    CHECK(hub.games().empty());
    CHECK_FALSE(hub.create_game("bad/name", "platformer"));
    CHECK_FALSE(hub.error().empty());
    REQUIRE_MESSAGE(hub.create_game("Coin Rush", "platformer"), hub.error());
    REQUIRE(hub.chosen().has_value());
    CHECK(*hub.chosen() == root / "games" / "Coin Rush");
    CHECK(std::filesystem::exists(root / "games" / "Coin Rush" / "scene.glb"));
  }
  std::string error;
  REQUIRE(create_game(root / "games" / "Second", "empty", error));
  ProjectHub hub(options);
  REQUIRE(hub.games().size() == 2);
  CHECK(hub.games().front().filename() == "Coin Rush");  // the recent one first
  for (int i = 0; i < kWarmupFrames; ++i) hub.frame();
  take_picture(hub, screenshot("hub_games"));
  CHECK_FALSE(hub.open_game(root / "nothing_here"));
  CHECK_FALSE(hub.chosen().has_value());
  CHECK(hub.open_game(root / "games" / "Second"));
  std::filesystem::remove_all(root);
}

TEST_CASE("scripts open in tabs that split side by side, and the side panels hide for room") {
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, editor_options(GpuChoice::Auto));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  std::string error;
  REQUIRE(app.scripts().open("player.rb", error) != nullptr);
  run(app, kFrameFrames);
  REQUIRE(app.scripts().open("coin.rb", error) != nullptr);
  run(app, kFrameFrames);
  REQUIRE(app.scripts().tabs().size() == 2);
  app.split_script_right("coin.rb");
  run(app, kFrameFrames);
  // The split tab now lives in its own dock node, apart from player.rb.
  const ImGuiWindow* player = ImGui::FindWindowByName(ui::script_window_name("player.rb").c_str());
  const ImGuiWindow* coin = ImGui::FindWindowByName(ui::script_window_name("coin.rb").c_str());
  REQUIRE(player != nullptr);
  REQUIRE(coin != nullptr);
  CHECK(player->DockId != coin->DockId);
  CHECK(coin->Pos.x > player->Pos.x);
  take_picture(app, screenshot("editor_split_scripts"));

  // Focus on code: hide the hierarchy, the inspector and the bottom panels.
  const float code_width = coin->Size.x + player->Size.x;
  app.panels() = {false, false, false};
  run(app, kFrameFrames);
  CHECK(ImGui::FindWindowByName(kHierarchyWindowName)->Active == false);
  CHECK(coin->Size.x + player->Size.x > code_width);  // the code got the room
  take_picture(app, screenshot("editor_focus_code"));
  app.panels() = {};
  run(app, kFrameFrames);
  CHECK(ImGui::FindWindowByName(kHierarchyWindowName)->Active);
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

namespace {

void paint_terrain_in_view(EditorApp& app, ObjectId terrain, float x, float y, float seconds) {
  app.terrain_tool().painting = true;
  REQUIRE(app.sculpt_at(x, y, seconds).has_value());
  const SceneDocument& document = app.session().document();
  const auto mesh = static_cast<std::size_t>(document.node(terrain).mesh);
  const auto& colors = document.desc().meshes.at(mesh).primitives.front().colors;
  REQUIRE_FALSE(colors.empty());
  CHECK(*std::min_element(colors.begin(), colors.end()) < config::kMaxColorByte);
  take_picture(app, screenshot("editor_terrain_tint"));
  app.terrain_tool().painting = false;
}

}  // namespace

TEST_CASE("a terrain is created, sculpted with the brush in the Scene view, and things land on its hills") {
  constexpr float kBrushSeconds = 1.0f;
  constexpr float kMinHill = 2.0f;  // meters raised by a second of the default brush
  constexpr float kDropHeight = 12.0f;
  constexpr float kBallRadius = 0.5f;  // half of the 1 m crate
  constexpr float kRestTolerance = 0.4f;
  constexpr int kFallFrames = 240;
  constexpr int kFlattenPasses = 4;
  constexpr float kFullFlatten = 1.0f;
  constexpr float kShoulder = 2.0f;  // meters from the middle of the plateau
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());  // the game advances the same on any machine
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  // GameObject > Terrain, away from the level; the camera looks down at it.
  const Vec3 place{200.0f, 0.0f, 0.0f};
  const ObjectId terrain = session.create_terrain(place);
  REQUIRE(terrain != kNoObject);
  CHECK(session.is_terrain(terrain));
  CHECK(session.selection() == terrain);
  app.camera().look_at(place + Vec3{0.0f, 40.0f, 30.0f}, place);
  run(app, kFrameFrames);

  // Hovering shows where the brush is without changing anything; holding it raises the ground.
  const float center_x = app.viewport_width() * kViewportCenter;
  const float center_y = app.viewport_height() * kViewportCenter;
  const auto hovered = app.sculpt_at(center_x, center_y, 0.0f);
  REQUIRE(hovered.has_value());
  CHECK(std::fabs(hovered->y) < kTolerance);
  const auto still_flat = session.terrain_hit(terrain, *hovered + Vec3{0.0f, kDropHeight, 0.0f}, {0.0f, -1.0f, 0.0f});
  REQUIRE(still_flat.has_value());
  CHECK(std::fabs(still_flat->y) < kTolerance);  // hovering sculpts nothing
  const auto brushed = app.sculpt_at(center_x, center_y, kBrushSeconds);
  REQUIRE(brushed.has_value());
  const auto peak = session.terrain_hit(terrain, *brushed + Vec3{0.0f, kDropHeight, 0.0f}, {0.0f, -1.0f, 0.0f});
  REQUIRE(peak.has_value());
  CHECK(peak->y > kMinHill);
  // The Flatten brush turns the rounded top into a plateau (something to stand on).
  for (int pass = 0; pass < kFlattenPasses; ++pass) {
    CHECK(session.sculpt_terrain(terrain, *peak, app.terrain_tool().radius, kFullFlatten, SculptMode::Flatten));
  }
  const auto top = session.terrain_hit(terrain, *brushed + Vec3{0.0f, kDropHeight, 0.0f}, {0.0f, -1.0f, 0.0f});
  REQUIRE(top.has_value());
  const auto shoulder =
      session.terrain_hit(terrain, *brushed + Vec3{kShoulder, kDropHeight, 0.0f}, {0.0f, -1.0f, 0.0f});
  REQUIRE(shoulder.has_value());
  CHECK(top->y - shoulder->y < kRestTolerance);  // level around the middle
  run(app, kFrameFrames);                        // the renderer picks the new shape up
  take_picture(app, screenshot("editor_terrain"));
  paint_terrain_in_view(app, terrain, center_x, center_y, kBrushSeconds);

  // A crate dropped over the hill comes to rest on its top, not on the flat ground the terrain
  // started as: the collider follows the sculpted shape.
  const ObjectId ball = session.create_primitive(PrimitiveShape::Cube, *top + Vec3{0.0f, kDropHeight, 0.0f});
  session.document().set_prop(ball, props::kBody, std::string("dynamic"));
  session.refresh_preview();
  app.play();
  REQUIRE(session.play_state() == PlayState::Playing);
  run(app, kFallFrames);
  const ObjectId live_ball = session.scene().find(session.document().node(ball).name);
  REQUIRE(live_ball != kNoObject);
  const Vec3 rest = session.scene().world_transform(live_ball).position;
  CHECK(rest.y > kMinHill * kViewportCenter);  // well above the flat ground
  CHECK(rest.y < top->y + kBallRadius + kRestTolerance);
  app.stop();

  // Undo takes it all back: the crate and its body, then the brush strokes.
  while (session.document().can_undo() && session.is_terrain(terrain)) session.undo();
  session.redo();  // the terrain itself comes back, flat as it was created
  const auto flat = session.terrain_hit(terrain, *brushed + Vec3{0.0f, kDropHeight, 0.0f}, {0.0f, -1.0f, 0.0f});
  REQUIRE(flat.has_value());
  CHECK(std::fabs(flat->y) < kTolerance);
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

TEST_CASE("the Paint brush paints a terrain's ground layer in the Scene view, and undo takes it back") {
  constexpr const char* kBeach = R"({"splat_size": 256, "layers": [
    {"name": "sand", "tint": "#d8c08a"}, {"name": "grass", "tint": "#3f7a2c"}]})";
  constexpr int kGrass = 1;
  constexpr float kBrushSeconds = 1.0f;
  constexpr float kMostlyGrass = 0.9f;
  const std::filesystem::path game = copy_game();
  std::string error;
  std::filesystem::create_directories(game / "terrains");
  REQUIRE_MESSAGE(write_text_file(game / "terrains" / "beach.json", kBeach, error), error);
  auto created = EditorApp::create(game, even_pace());
  if (auto* message = std::get_if<std::string>(&created)) FAIL(*message);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  // A terrain away from the level that names its ground layers: the editor draws them.
  const Vec3 place{200.0f, 0.0f, 0.0f};
  const ObjectId terrain = session.create_terrain(place);
  REQUIRE(terrain != kNoObject);
  session.document().set_prop(terrain, props::kTerrainLayers, std::string("beach"));
  session.refresh_preview();
  REQUIRE(session.terrain_layers(terrain) != nullptr);
  CHECK(session.preview_desc().terrains.size() == 1);
  app.camera().look_at(place + Vec3{0.0f, 40.0f, 30.0f}, place);
  app.terrain_tool().sculpting = false;
  app.terrain_tool().painting = true;
  app.terrain_tool().layer = kGrass;
  app.terrain_tool().layer_strength = 1.0f;
  run(app, kFrameFrames);

  // One stroke in the middle of the view turns the ground under it to grass.
  const float center_x = app.viewport_width() * kViewportCenter;
  const float center_y = app.viewport_height() * kViewportCenter;
  const auto brushed = app.sculpt_at(center_x, center_y, kBrushSeconds);
  REQUIRE(brushed.has_value());
  const TerrainLayers& layers = *session.terrain_layers(terrain);
  const LayerWeights middle = splat_weights_at(layers.splat, kViewportCenter, kViewportCenter);
  CHECK(middle[kGrass] > kMostlyGrass);
  run(app, kFrameFrames);  // the renderer picks the new weights up
  take_picture(app, screenshot("editor_terrain_layer_brush"));

  session.undo();
  CHECK(splat_weights_at(session.terrain_layers(terrain)->splat, kViewportCenter, kViewportCenter)[kGrass] == 0.0f);
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

namespace {

class PreferencesHome {
 public:
  explicit PreferencesHome(const std::filesystem::path& directory) : previous_(platform::user_data_dir()) {
    platform::set_user_data_dir(directory);
  }
  ~PreferencesHome() { platform::set_user_data_dir(previous_); }
  PreferencesHome(const PreferencesHome&) = delete;
  PreferencesHome& operator=(const PreferencesHome&) = delete;

 private:
  std::filesystem::path previous_;
};

void check_compact_preferences(EditorApp& app) {
  app.open_preferences();
  run(app, kWarmupFrames);
  CHECK(ui::scaled(1.0f) == kMaxEditorScale);
  const auto* popup = ImGui::FindWindowByName("Preferences###editor_preferences");
  REQUIRE(popup != nullptr);
  REQUIRE(popup->Active);
  CHECK(popup->Size.y <= ImGui::GetMainViewport()->WorkSize.y);
  CHECK(popup->ScrollMax.y > 0.0f);
  take_picture(app, screenshot("editor_preferences_200"));
}

}  // namespace

TEST_CASE("Preferences can scroll on a compact window at 200 percent") {
  constexpr int kCompactWidth = 900;
  constexpr int kCompactHeight = 520;
  const auto game = copy_game();
  const PreferencesHome home(game / "user-data");
  const EditorPreferences defaults;
  auto manual = defaults;
  manual.interface_scale = kMaxEditorScale;
  std::string error;
  REQUIRE_MESSAGE(write_editor_preferences(editor_preferences_file(), defaults, manual, error), error);
  auto created = EditorApp::create(game, even_pace());
  if (auto* failure = std::get_if<std::string>(&created)) FAIL(*failure);
  auto& app = std::get<std::unique_ptr<EditorApp>>(created);
  SetWindowSize(kCompactWidth, kCompactHeight);
  run(*app, kWarmupFrames);
  check_compact_preferences(*app);
  app.reset();
  std::filesystem::remove_all(game);
}

TEST_CASE("a second scene is made, edited, saved, reopened and played in the editor") {
  constexpr const char* kSecondScene = "level_two";
  constexpr const char* kThirdScene = "level_three";
  constexpr const char* kAddedObject = "Sphere";  // what a new sphere is called
  constexpr float kAbove = 3.0f;                  // meters over the new scene's ground
  constexpr int kExpectedErrors = 1;              // the second New scene of the same name, refused
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  // File > New scene: scenes/level_two.glb, opened at once (nothing unsaved stood in the way).
  REQUIRE(app.new_scene(kSecondScene));
  CHECK(session.scene_name() == kSecondScene);
  CHECK(has(app.files().scenes, kSecondScene));
  CHECK_FALSE(app.new_scene(kSecondScene));  // it exists now
  CHECK(session.scene().find("Ground") != kNoObject);

  // Edit it and save: the edit goes to its own file, not to scene.glb.
  REQUIRE(session.create_primitive(PrimitiveShape::Sphere, {0.0f, kAbove, 0.0f}) != kNoObject);
  app.save();
  CHECK_FALSE(session.document().dirty());
  const std::filesystem::path second_file = game / config::kScenesDirName / "level_two.glb";
  const LoadResult saved = load_gltf_scene(second_file.string());
  REQUIRE(saved.ok);
  CHECK(saved.scene.find_node(kAddedObject) != kNoIndex);
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_second_scene"));

  // Back to the game's scene.glb, then the second scene again, as a double click opens them.
  app.open_scene(config::kMainSceneName);
  CHECK(session.document().path() == game / config::kSceneFileName);
  run(app, kFrameFrames);
  app.open_scene(kSecondScene);
  CHECK(session.document().path() == second_file);
  CHECK(session.scene().find(kAddedObject) != kNoObject);
  CHECK_FALSE(session.document().can_undo());  // its own, fresh history

  // Play starts from it, by its name. Stop comes back to it.
  app.play();
  REQUIRE(session.play_state() == PlayState::Playing);
  CHECK(session.runtime()->scene_name() == kSecondScene);
  run(app, kPlayFrames);
  CHECK(session.scene().find(kAddedObject) != kNoObject);
  take_picture(app, screenshot("editor_second_scene_playing"));
  app.stop();
  CHECK(session.scene_name() == kSecondScene);
  CHECK(y_of(session, kAddedObject) == doctest::Approx(kAbove));

  // With unsaved edits, opening another scene waits for the user's answer.
  session.create_empty(app.spawn_point());
  app.open_scene(config::kMainSceneName);
  REQUIRE(app.pending_action());
  CHECK(app.pending_action()->scene == config::kMainSceneName);
  CHECK(session.scene_name() == kSecondScene);
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_unsaved_scene_dialog"));
  CHECK(session.scene_name() == kSecondScene);  // until Save or Discard

  // Discard: main opens, and the second scene's file keeps what was saved.
  const int second_saved = node_count_of(second_file);
  choose(app, UnsavedChoice::Discard);
  CHECK_FALSE(app.pending_action());
  CHECK(session.scene_name() == config::kMainSceneName);
  CHECK(node_count_of(second_file) == second_saved);

  // New scene with unsaved edits: nothing is made before the answer, nor after Cancel.
  const std::filesystem::path main_file = game / config::kSceneFileName;
  const int main_saved = node_count_of(main_file);
  const std::filesystem::path third_file = game / config::kScenesDirName / "level_three.glb";
  session.create_empty(app.spawn_point());
  REQUIRE(app.new_scene(kThirdScene));
  CHECK_FALSE(std::filesystem::exists(third_file));
  run(app, kFrameFrames);
  choose(app, UnsavedChoice::Cancel);
  CHECK_FALSE(app.pending_action());
  CHECK_FALSE(std::filesystem::exists(third_file));
  CHECK(session.scene_name() == config::kMainSceneName);
  CHECK(session.document().dirty());

  // Save: main keeps the edit, and the new scene is made and opened.
  REQUIRE(app.new_scene(kThirdScene));
  run(app, kFrameFrames);
  choose(app, UnsavedChoice::Save);
  CHECK_FALSE(app.pending_action());
  CHECK(node_count_of(main_file) == main_saved + 1);
  CHECK(std::filesystem::exists(third_file));
  CHECK(session.scene_name() == kThirdScene);

  CHECK(app.console().error_count() == kExpectedErrors);
  std::filesystem::remove_all(game);
}

TEST_CASE("objects are selected by clicks and a rectangle, duplicated, and copied into another scene") {
  constexpr const char* kSecondScene = "level_two";
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);
  const int main_nodes = session.document().node_count();

  // A rectangle over the whole Scene view selects the objects that show in it.
  session.select_by_name("Coin1");
  app.frame_selection();
  run(app, kFrameFrames);
  app.select_in_box({0.0f, 0.0f, app.viewport_width(), app.viewport_height()}, BoxMode::Replace);
  CHECK(session.selected().several());
  CHECK(session.selected().contains(session.scene().find("Coin1")));
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_box_selected"));

  // Ctrl-click: the coin, then a crate is added to it. Both are duplicated in one undo step.
  app.pick_at(app.viewport_width() * kViewportCenter, app.viewport_height() * kViewportCenter);
  REQUIRE(session.selected().size() == 1);
  session.click_select(session.scene().find("Crate1"), ClickMode::Toggle);
  REQUIRE(session.selected().size() == 2);
  session.duplicate_selection();
  CHECK(session.scene().find("Coin1.001") != kNoObject);
  CHECK(session.scene().find("Crate1.001") != kNoObject);
  CHECK(session.document().node_count() == main_nodes + 2);
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_group_duplicated"));
  session.undo();
  CHECK(session.document().node_count() == main_nodes);

  // Copy: the objects go on the system's clipboard as text. Pasted into a new scene, they stay.
  session.select_all({session.scene().find("Coin1"), session.scene().find("Crate1")});
  app.copy_selection();
  const char* clipboard = ImGui::GetClipboardText();  // what the window's clipboard holds
  REQUIRE(clipboard != nullptr);
  CHECK(object_clipboard::from_text(clipboard));
  REQUIRE(app.new_scene(kSecondScene));
  const int second_nodes = session.document().node_count();
  app.paste();
  CHECK(session.document().node_count() == second_nodes + 2);
  CHECK(session.selected().size() == 2);
  CHECK(session.scene().find("Coin1") != kNoObject);
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_pasted_into_scene"));
  app.save();
  const LoadResult saved = load_gltf_scene((game / config::kScenesDirName / "level_two.glb").string());
  REQUIRE(saved.ok);
  CHECK(saved.scene.find_node("Crate1") != kNoIndex);
  CHECK(saved.scene.find_node("Coin1") != kNoIndex);

  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

TEST_CASE("a picture dropped on the editor goes to images/, and a material shows it once saved") {
  const std::filesystem::path game = copy_game();
  const std::filesystem::path desk = redgem::test::temp_root() / "redgem_editor_pictures";
  std::filesystem::remove_all(desk);
  std::filesystem::create_directories(desk);
  std::filesystem::copy_file(std::filesystem::path(REDGEM_FIXTURES_DIR) / "images" / "sniff.png", desk / "wood.png");
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  app.add_files({desk / "wood.png"});
  CHECK(has(app.files().images, "wood.png"));
  CHECK(std::filesystem::exists(game / config::kImagesDirName / "wood.png"));
  CHECK(app.panel_state().project.folder == ui::ProjectFolder::Images);

  // As the Inspector's Color map slot does when the picture is picked: one undo step.
  session.select_by_name("Crate1");
  app.frame_selection();
  SceneDocument& doc = session.document();
  const int material = doc.material_of(session.selection());
  REQUIRE(material != kNoIndex);
  std::string error;
  const int image = doc.add_image(game / config::kImagesDirName / "wood.png", error);
  REQUIRE_MESSAGE(image != kNoIndex, error);
  MaterialDesc textured = doc.material(material);
  textured.base_color_image = image;
  doc.set_material(material, textured);
  run(app, kFrameFrames);
  take_picture(app, screenshot("editor_textured_crate"));

  app.save();
  const LoadResult saved = load_gltf_scene((game / config::kSceneFileName).string());
  REQUIRE(saved.ok);
  const NodeDesc& crate = saved.scene.nodes[saved.scene.find_node("Crate1")];
  const int saved_material = saved.scene.meshes[crate.mesh].primitives.front().material;
  CHECK(saved.scene.materials[saved_material].base_color_image != kNoIndex);

  // Undo takes the picture off again; the scene still draws.
  session.undo();
  CHECK(doc.material(material).base_color_image != image);
  run(app, kFrameFrames);
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(desk);
  std::filesystem::remove_all(game);
}

TEST_CASE("the live editor bridge edits through the frame hook and undo updates the viewport") {
  using namespace redgem::tools;
  const auto game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorApp>>(created));
  auto& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  test::FrameWaitClock clock;
  auto server = enable_editor_bridge(app, clock.reading());
  REQUIRE(server != nullptr);
  auto reply = std::async(std::launch::async, [&] {
    return call_editor(game, server->connection_file(), "scene_edit",
                       {{"action", "set"}, {"object", "Coin1"}, {"assignments", {"position=1,2,3"}}}, clock.reading());
  });
  clock.pump(app, reply);
  const auto result = reply.get();
  REQUIRE_MESSAGE(result["isError"] == false, result.dump());
  CHECK(app.session().document().dirty());
  const auto selected = app.session().selection();
  REQUIRE(selected != kNoObject);
  CHECK(app.session().scene().at(selected).local.position.y == doctest::Approx(2));
  take_picture(app, screenshot("mcp_live_edit"));
  app.session().undo();
  run(app, kFrameFrames);
  CHECK_FALSE(app.session().document().dirty());
  app.set_frame_hook({});
}

namespace {
redgem::tools::mcp::Json editor_call(EditorApp& app, redgem::tools::EditorBridge& server, test::FrameWaitClock& clock,
                                     const redgem::tools::mcp::Json& args) {
  auto reply = std::async(std::launch::async, [&] {
    return redgem::tools::call_editor(app.session().game_dir(), server.connection_file(), "editor", args,
                                      clock.reading());
  });
  clock.pump(app, reply);
  const auto result = reply.get();
  REQUIRE_MESSAGE(result["isError"] == false, result.dump());
  return result;
}
}  // namespace

TEST_CASE("MCP controls real editor play and returns a bounded viewport image") {
  const auto game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorApp>>(created));
  auto& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  test::FrameWaitClock clock;
  auto server = enable_editor_bridge(app, clock.reading());
  REQUIRE(server);
  editor_call(app, *server, clock, {{"action", "play"}});
  CHECK(app.session().play_state() == PlayState::Playing);
  editor_call(app, *server, clock, {{"action", "pause"}});
  CHECK(app.session().play_state() == PlayState::Paused);
  editor_call(app, *server, clock, {{"action", "step"}});
  CHECK(app.session().play_state() == PlayState::Paused);
  editor_call(app, *server, clock, {{"action", "resume"}});
  CHECK(app.session().play_state() == PlayState::Playing);
  editor_call(app, *server, clock, {{"action", "stop"}});
  CHECK(app.session().editing());
  CHECK_FALSE(app.session().document().dirty());
  // (The largest capture still crosses the bridge, base64 and all.)
  const auto largest = editor_call(app, *server, clock, {{"action", "capture"}, {"max_size", 1024}});
  CHECK(largest["content"][0]["type"] == "image");
  CHECK(largest.dump().size() <= tools::bridge::kMaxReply);
  const auto result = editor_call(app, *server, clock, {{"action", "capture"}, {"max_size", 256}});
  const auto bytes = object_clipboard::base64_decode(result["content"][0]["data"]);
  REQUIRE(bytes);
  CHECK(result.dump().size() <= tools::bridge::kMaxReply);
  Image image = LoadImageFromMemory(".png", bytes->data(), static_cast<int>(bytes->size()));
  REQUIRE(image.data != nullptr);
  CHECK(std::max(image.width, image.height) <= 256);
  UnloadImage(image);
  auto file = screenshot("mcp_viewport");
  file.replace_extension(".png");
  std::string error;
  std::filesystem::create_directories(file.parent_path());
  CHECK(write_bytes_file(file, *bytes, error));
  app.set_frame_hook({});
}

TEST_CASE("a hinge added in the Inspector holds a lid that swings to its limit on Play") {
  constexpr double kLimit = 45.0;     // degrees the lid may fall
  constexpr float kLidHeight = 6.0f;  // meters above the spawn point, clear of the level
  constexpr float kSettled = 0.1f;    // meters
  const std::filesystem::path game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  EditorApp& app = *std::get<std::unique_ptr<EditorApp>>(created);
  EditorSession& session = app.session();
  run(app, kWarmupFrames);

  // Add Component > Joint > hinge on a dynamic cube, then the Joint card's anchor, axis and limits.
  const Vec3 spot = app.spawn_point() + Vec3::up() * kLidHeight;
  const ObjectId lid = session.create_primitive(PrimitiveShape::Cube, spot);
  SceneDocument& doc = session.document();
  doc.set_prop(lid, props::kBody, PropertyValue(std::string(props::kBodyDynamic)));
  session.add_joint(lid, JointKind::Hinge);
  doc.set_prop(lid, props::kJointAnchor[0], -0.5);
  doc.set_prop(lid, props::kJointAxis[1], 0.0);
  doc.set_prop(lid, props::kJointAxis[2], 1.0);
  doc.set_prop(lid, props::kJointLow, -kLimit);
  doc.set_prop(lid, props::kJointHigh, 0.0);
  session.refresh_preview();
  session.select(lid);
  run(app, kFrameFrames);  // the Inspector shows its Joint card, the Scene view its hinge
  take_picture(app, screenshot("editor_joint"));

  const std::string name = doc.node(lid).name;
  app.play();
  REQUIRE(session.play_state() == PlayState::Playing);
  run(app, kPlayFrames * 2);
  const float drop = std::sin(degrees_to_radians(static_cast<float>(kLimit))) * 0.5f;
  CHECK(std::fabs(y_of(session, name) - (spot.y - drop)) < kSettled);
  app.stop();
  CHECK(y_of(session, name) == doctest::Approx(spot.y));
  CHECK(app.console().error_count() == 0);
  std::filesystem::remove_all(game);
}

TEST_CASE("MCP saves the open scene as another and opens the game's scenes in the real editor") {
  const auto game = copy_game();
  auto created = EditorApp::create(game, even_pace());
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorApp>>(created));
  auto& app = *std::get<std::unique_ptr<EditorApp>>(created);
  run(app, kWarmupFrames);
  test::FrameWaitClock clock;
  auto server = enable_editor_bridge(app, clock.reading());
  REQUIRE(server);
  editor_call(app, *server, clock, {{"action", "save_as"}, {"scene", "cave"}});
  CHECK(app.session().scene_name() == "cave");
  CHECK(std::filesystem::exists(game / config::kScenesDirName / "cave.glb"));
  editor_call(app, *server, clock, {{"action", "open_scene"}, {"scene", config::kMainSceneName}});
  CHECK(app.session().scene_name() == config::kMainSceneName);
  run(app, kFrameFrames);
  CHECK(app.console().error_count() == 0);
  app.set_frame_hook({});
  std::filesystem::remove_all(game);
}
