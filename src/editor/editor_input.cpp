// Part of EditorApp: the keyboard and mouse outside the panels. Shortcuts, and flying the camera.

#include "editor/editor_app.hpp"

#include <imgui.h>
#include <raylib.h>

#include "editor/editor_logic.hpp"
#include "editor/keyboard.hpp"
#include "editor/scene_viewport.hpp"

namespace redgem {
namespace {

using namespace keyboard;

// Gizmo shortcuts stay out of flying and other modified shortcuts.
bool keys_fly_camera() { return ctrl_down() || IsMouseButtonDown(MOUSE_BUTTON_RIGHT); }

}  // namespace

void EditorApp::handle_shortcuts() {
  // Esc is the only key the game does not own while playing.
  if (!editing() && escape_pressed() && escape_stops_game()) {
    stop();
    return;
  }
  if (shortcuts_blocked()) return;
  const bool was_editing = editing();  // Play and Stop below take effect on the next frame's shortcuts
  if (ctrl_down()) handle_window_shortcuts(was_editing);
  if (was_editing) handle_editing_shortcuts();
}

// Shortcuts stay out of what is typed into a field, and of a drag or a dialog.
bool EditorApp::shortcuts_blocked() const { return ImGui::GetIO().WantTextInput || editing_blocked(); }

bool EditorApp::escape_pressed() const {
  return editor_logic::key_went_down(KEY_ESCAPE, IsKeyPressed(KEY_ESCAPE), take_pressed_keys());
}

bool EditorApp::escape_stops_game() const {
  return editor_logic::escape_stops_game({!editing(), IsCursorHidden(), shortcuts_blocked()});
}

// Ctrl + a key, whether a game runs or not: Play / Stop, the panel toggles (as in VS Code), and
// whether the game fills the screen.
void EditorApp::handle_window_shortcuts(bool was_editing) {
  if (IsKeyPressed(KEY_P)) was_editing ? play_after_note() : stop();
  if (IsKeyPressed(KEY_B)) (alt_down() ? panels_.side : panels_.hierarchy) ^= true;
  if (IsKeyPressed(KEY_J)) panels_.bottom ^= true;
  if (IsKeyPressed(KEY_F11)) set_play_fullscreen(!preferences_.play_fullscreen);
}

void EditorApp::handle_editing_shortcuts() {
  if (ctrl_down()) handle_document_shortcuts();
  if (IsKeyPressed(KEY_DELETE)) session_->delete_selection();
  if (keys_fly_camera()) return;
  if (IsKeyPressed(KEY_F)) frame_selection();
  gizmo_.use_keys();
}

// Ctrl + a key, while editing.
void EditorApp::handle_document_shortcuts() {
  if (IsKeyPressed(KEY_S)) save();
  if (!panel_state_.menu_theme.focused) handle_history_shortcuts();
  if (IsKeyPressed(KEY_D)) session_->duplicate_selection();
  handle_clipboard_shortcuts();
}

// Ctrl + Z (Shift: redo) or Y, on the scene: the Menu panel has its own while it has the keyboard.
void EditorApp::handle_history_shortcuts() {
  if (IsKeyPressed(KEY_Z)) shift_down() ? session_->redo() : session_->undo();
  if (IsKeyPressed(KEY_Y)) session_->redo();
}

// Ctrl + X, C or V; with Shift, V pastes under the selected object.
void EditorApp::handle_clipboard_shortcuts() {
  if (IsKeyPressed(KEY_C)) copy_selection();
  if (IsKeyPressed(KEY_X)) cut_selection();
  if (IsKeyPressed(KEY_V)) shift_down() ? paste_into(session_->selection()) : paste();
}

void EditorApp::update_camera() {
  if (!mouse_steers_camera()) return;
  FlyInput input;
  input.dt = frame_seconds();
  input.zoom = GetMouseWheelMove();
  if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
    const Vector2 delta = GetMouseDelta();
    input.look_x = delta.x;
    input.look_y = delta.y;
    steer(input, fly_keys(preferences_.fly_bindings));
  }
  camera_.update(input);
}

bool EditorApp::mouse_steers_camera() const { return editing() && viewport_->hovered; }

}  // namespace redgem
