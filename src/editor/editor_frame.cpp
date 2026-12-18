// Part of EditorApp: one frame, and what the editor keeps up with between frames (the files of
// the game, what was dropped on the window, the running game, the window's title).

#include "editor/editor_app.hpp"

#include <imgui.h>
#include <raylib.h>
#include <ImGuizmo.h>

#include <utility>

#include "core/log.hpp"
#include "core/math.hpp"
#include "editor/editor_config.hpp"
#include "editor/editor_logic.hpp"
#include "editor/scene_overlays.hpp"
#include "editor/scene_viewport.hpp"
#include "editor/ui/dpi.hpp"
#include "editor/ui/interface.hpp"
#include "render/renderer.hpp"
#include "render/window.hpp"

namespace redgem {
namespace {

using namespace editor_config;

constexpr float kBusyNotePadding = 16.0f;  // pixels around the text of a busy note
constexpr int kWindowSettleFrames = 30;    // frames the window is held to its size after the game filled the screen

// The Project panel shows the folder of what a drop added: models first, then pictures, then sounds.
ui::ProjectFolder folder_to_show(const DropReport& report, ui::ProjectFolder shown) {
  if (!report.models.empty()) return ui::ProjectFolder::Models;
  if (!report.images.empty()) return ui::ProjectFolder::Images;
  return report.sounds.empty() ? shown : ui::ProjectFolder::Sounds;
}

}  // namespace

void EditorApp::frame() {
  ++frame_count_;
  frame_seconds_ = clock_();
  update_before_drawing();
  window_->begin_frame();
  ClearBackground(rgba(kViewportBackground));
  renderer_->begin_scene_texture_use();
  draw_interface();
  window_->end_frame();
  renderer_->end_scene_texture_use();
}

void EditorApp::update_before_drawing() {
  autosave_scene();
  check_files_on_disk();
  if (frame_hook_) frame_hook_(*this);
  agent_panel_->poll();  // (an agent waits on its answers whether or not its panel is shown)
  changes_panel_->poll();
  take_waiting_work();
  handle_shortcuts();
  update_camera();
  step_game();
  render_viewport_texture();
  update_title();
}

// The game is fed and steps; what follows the step: the gizmos of the picture just presented,
// the game quitting by itself, and the menu preview keeping up with the theme.
void EditorApp::step_game() {
  feed_game();
  session_->tick(frame_seconds());
  take_playing_gizmos();
  if (session_->runtime() == nullptr) retire_game_view();
  menu_preview_->follow(session_->runtime(), menu_theme_->menu(), menu_theme_->version());
}

// What came in since the last frame: a build that ended, files dropped on the window, a command
// whose note was shown.
void EditorApp::take_waiting_work() {
  take_build_outcome();
  take_dropped_files();
  run_noted_command();
}

void EditorApp::draw_interface() {
  interface_->begin_frame();
  ImGuizmo::BeginFrame();
  gizmo_drawn_ = false;
  game_fills_screen() ? draw_game_alone() : draw_editor_interface();
  end_abandoned_gizmo_drag();
  draw_busy_note();
  interface_->end_frame();
}

void EditorApp::draw_editor_interface() {
  draw_menu_bar();
  draw_toolbar();
  draw_status_bar();
  draw_rail();
  draw_dockspace();
  draw_panels();
  draw_agent_tip();
  draw_build_status();
  draw_dialogs();
}

void EditorApp::run_after_note(std::string note, std::function<void()> command) {
  noted_command_ = NotedCommand{std::move(note), std::move(command)};  // (the last asked for: one at a time)
}

std::optional<std::string> EditorApp::busy_note() const {
  if (!noted_command_) return std::nullopt;
  return noted_command_->note;
}

// Runs once the note is on screen: a frame drew it, and that frame was shown.
void EditorApp::run_noted_command() {
  if (!noted_command_ || noted_command_->shown_in_frame == NotedCommand::kNotShown) return;
  const std::function<void()> command = std::move(noted_command_->command);
  noted_command_.reset();
  command();
}

// In the middle of the window, over everything else, until the command ran.
void EditorApp::draw_busy_note() {
  if (!noted_command_) return;
  noted_command_->shown_in_frame = frame_count_;
  const char* note = noted_command_->note.c_str();
  const ImVec2 padding(ui::scaled(kBusyNotePadding), ui::scaled(kBusyNotePadding));
  const ImVec2 size = ImGui::CalcTextSize(note);
  const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
  const ImVec2 min(center.x - size.x * kHalf - padding.x, center.y - size.y * kHalf - padding.y);
  const ImVec2 max(center.x + size.x * kHalf + padding.x, center.y + size.y * kHalf + padding.y);
  ImDrawList* draw = ImGui::GetForegroundDrawList();
  draw->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_PopupBg), ui::scaled(kOverlayRounding));
  draw->AddText(ImVec2(min.x + padding.x, min.y + padding.y), ImGui::GetColorU32(ImGuiCol_Text), note);
}

void EditorApp::end_abandoned_gizmo_drag() {
  if (!gizmo_drag_abandoned()) return;
  gizmo_dragging_ = false;
  session_->document().drop_checkpoint_if_unchanged();
}

void EditorApp::take_dropped_files() {
  if (!IsFileDropped()) return;
  const FilePathList dropped = LoadDroppedFiles();
  const std::vector<std::filesystem::path> files(dropped.paths, dropped.paths + dropped.count);
  UnloadDroppedFiles(dropped);
  add_files(files);
}

void EditorApp::add_files(const std::vector<std::filesystem::path>& files) {
  report_drop(add_dropped_files(session_->game_dir(), files));
  rescan_files();
}

void EditorApp::report_drop(const DropReport& report) {
  for (const std::string& model : report.models) log::info("added " + model + ": drag it from Models into the scene");
  for (const std::string& sound : report.sounds) log::info("added " + sound + " to the game's sounds");
  for (const std::string& image : report.images) {
    log::info("added " + image + " to the game's images: pick it in a material's texture slots");
  }
  for (const std::string& refused : report.refused) log::warning("not added: " + refused);
  panel_state_.project.folder = folder_to_show(report, panel_state_.project.folder);
}

void EditorApp::check_files_on_disk() {
  if (reloaded_from_disk()) upload_preview_assets();
  if (time_to(kAssetScanFrames)) {
    rescan_files();
    scripts_->sync_with_disk();
    session_->lay_scenery_if_stale();
    if (can_reload_scripts()) session_->runtime()->scripts().reload_scripts();
  }
}

bool EditorApp::reloaded_from_disk() { return time_to(kReloadCheckFrames) && session_->reload_if_changed_on_disk(); }

// The running game reads its keys and mouse through the Scene view, while the view has the focus.
void EditorApp::feed_game() {
  if (game_view_) game_view_->set_physics_debug(physics_debug_ ? session_->runtime() : nullptr);
  fit_window_to_game();
  settle_window();
  game_input_.next_frame(game_has_input(), IsCursorHidden());
  game_input_.origin_x = viewport_->screen_x;
  game_input_.origin_y = viewport_->screen_y;
  // Nobody playing asks for the pointer: it goes back to the person at the machine.
  if (!game_input_.enabled) release_pointer();
}

// (Their lines go into the game's next picture, drawn from where the objects are now.)
void EditorApp::take_playing_gizmos() {
  playing_gizmos_.clear();
  npc_labels_drawn_ = 0;  // until the Scene view draws some this frame
  if (!game_view_) return;
  playing_gizmos_ = selected_npc_gizmos();
  game_view_->set_gizmo_lines(npc_gizmo_debug_lines(playing_gizmos_));
}

void EditorApp::fit_window_to_game() {
  if (game_fills_screen() == window_before_game_.has_value()) return;
  if (const auto before = std::exchange(window_before_game_, std::nullopt)) return put_window_back(*before);
  // (Still settling after the last game: where it is being put back to is where it was.)
  window_before_game_ = window_back_to_ ? *window_back_to_ : window_place();
  window_back_to_.reset();
  window_->reshape(WindowMode::Borderless, window_->monitor_size());
}

// As the window is sized (not its pixels), where it stands, and whether it fills the desk.
EditorApp::WindowPlace EditorApp::window_place() const {
  const Vector2 position = GetWindowPosition();
  return {{GetScreenWidth(), GetScreenHeight()},
          static_cast<int>(position.x),
          static_cast<int>(position.y),
          IsWindowMaximized()};
}

void EditorApp::put_window_back(const WindowPlace& place) {
  window_->reshape(WindowMode::Windowed, place.size);
  if (!editing()) pending_focus_ = kViewportWindow;  // the game, still running, keeps the keyboard
  if (place.maximized) return MaximizeWindow();      // (the system sizes it)
  window_back_to_ = place;
  window_settle_frames_ = kWindowSettleFrames;
}

// Back to the size and the place the window had. The system gives the window its border back
// over the next frames, and may size it as it likes meanwhile: it is put back until it is there.
void EditorApp::settle_window() {
  if (!window_back_to_) return;
  const bool given_up = --window_settle_frames_ <= 0;
  if (given_up || window_is(*window_back_to_)) {
    window_back_to_.reset();
    return;
  }
  SetWindowSize(window_back_to_->size.width, window_back_to_->size.height);
  SetWindowPosition(window_back_to_->x, window_back_to_->y);
}

bool EditorApp::window_is(const WindowPlace& place) const {
  const Vector2 position = GetWindowPosition();
  const bool sized = GetScreenWidth() == place.size.width && GetScreenHeight() == place.size.height;
  return sized && static_cast<int>(position.x) == place.x && static_cast<int>(position.y) == place.y;
}

void EditorApp::set_play_fullscreen(bool fullscreen) {
  if (preferences_.play_fullscreen == fullscreen) return;
  EditorPreferences values = preferences_;
  values.play_fullscreen = fullscreen;
  std::string error;
  if (!write_editor_preferences(editor_preferences_file(), preferences_, values, error)) log::warning(error);
  preferences_.play_fullscreen = fullscreen;  // (for this session even when it could not be saved)
}

void EditorApp::release_pointer() { window_->set_cursor_locked(false); }

bool EditorApp::game_has_input() const { return viewport_->focused && session_->play_state() == PlayState::Playing; }

void EditorApp::retire_game_view() {
  if (!game_view_) return;
  release_pointer();  // (before anything that takes time: the user is never left without it)
  if (game_view_->switched_scene()) begin_preview_restore();  // back to the edited scene's assets
  game_view_.reset();
}

void EditorApp::update_title() {
  const std::string title = editor_logic::window_title(session_->game_dir().filename().string(), session_->scene_name(),
                                                       session_->document().dirty(), !editing());
  if (title == title_) return;
  title_ = title;
  window_->set_title(title_);
}

}  // namespace redgem
