// Part of EditorApp: the commands, the same ones the menus, the toolbar and the shortcuts use.

#include "editor/editor_app.hpp"

#include <imgui.h>

#include "core/log.hpp"
#include "core/translations.hpp"
#include "scene/prefabs.hpp"
#include "editor/editor_config.hpp"
#include "editor/editor_logic.hpp"
#include "editor/keyboard.hpp"
#include "editor/node_tree.hpp"
#include "editor/picking.hpp"
#include "editor/scene_viewport.hpp"
#include "editor/ui/style.hpp"
#include "render/render_math.hpp"
#include "render/renderer.hpp"
#include "render/window.hpp"

namespace redgem {
namespace {

using namespace editor_config;
using render_math::to_vec3;

// A linked object may be an empty root with geometry well away from its placement pivot.
std::vector<int> framed_parts(EditorSession& session, ObjectId id) {
  if (!session.editing() || session.document().node(id).props.count(props::kPrefabFile) == 0) return {id};
  auto parts = node_tree::subtree(session.preview_desc().nodes, id);
  const auto empty = [&session](int part) { return session.scene().at(part).mesh == kNoIndex; };
  parts.erase(std::remove_if(parts.begin(), parts.end(), empty), parts.end());
  return parts.empty() ? std::vector<int>{id} : parts;
}

}  // namespace

bool EditorApp::can_reload_scripts() const {
  const bool manipulating = gizmo_dragging_ || stroke_started_;
  const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  return session_->runtime() && !manipulating && !popup;
}
void EditorApp::reload_scripts() {
  if (!session_->runtime()) return;
  if (!save_scripts()) return;
  session_->runtime()->scripts().reload_scripts(true);
}
bool EditorApp::save_scripts() {
  std::string error;
  if (scripts_->save_all(error)) return true;
  log::error(error);
  return false;
}

// Typing to the agent leaves the scene free: that is where its edits are asked for.
bool EditorApp::interaction_active() const {
  return gizmo_dragging_ || stroke_started_ || ui::item_active_outside(kAgentWindow) ||
         ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
}

void EditorApp::play() {
  save_scripts();  // like an IDE "save all": the game must run the code on screen
  rescan_files();
  const bool was_restoring = restoring_preview();
  const bool unchanged_assets = game_finds_preview_uploaded();
  drop_preview_restore();  // (the game sends its own scene; what was readied would be in its way)
  game_view_ =
      std::make_unique<GameView>(*window_, *renderer_, *viewport_, game_input_, card_quality_, unchanged_assets);
  if (!start_game()) {
    if (was_restoring) begin_preview_restore();
    return;
  }
  // The game gets the keyboard right away, unless the user is typing somewhere: Play an agent pressed
  // must not take its message box from under the user's fingers.
  if (!ImGui::GetIO().WantTextInput) ImGui::SetWindowFocus(kViewportWindow);
}

void EditorApp::play_after_note() {
  run_after_note(tr("editor.busy.starting_game"), [this] { play(); });
}

bool EditorApp::start_game() {
  std::string error;
  if (session_->play({game_input_, audio_.get(), game_view_.get()}, error)) return true;
  log::error("cannot play: " + error);
  game_view_.reset();
  return false;
}

// Whether the edited scene's assets are on the card as the game would send them first: no prefab
// expands when it starts, and they are not still being sent back after an earlier game.
bool EditorApp::game_finds_preview_uploaded() const {
  return !prefabs::has_references(session_->document().desc()) && !restoring_preview();
}

void EditorApp::stop() {
  if (session_->runtime() != nullptr) release_pointer();  // first: tearing a big game down takes time
  session_->stop();
  retire_game_view();
}

void EditorApp::preview_menu(const std::string& screen) {
  if (editing()) play();
  if (session_->runtime() != nullptr) menu_preview_->show(screen);
}

void EditorApp::toggle_pause() { session_->pause(session_->play_state() == PlayState::Playing); }

void EditorApp::save() {
  std::string error;
  if (!session_->save(error)) log::error("save failed: " + error);
}

void EditorApp::request_exit(EditorExit action) {
  exit_action_ = action;
  noted_command_.reset();  // (a game or a scene asked for just before is not started behind the question)
  if (building()) {
    leave_after_build_ = true;  // (asked again when it ends: what is unsaved then is what counts)
    return;
  }
  if (!editing()) stop();
  if (unsaved_work()) {
    pending_ = PendingAction{PendingAction::Kind::Leave, {}};  // whatever else was waiting
  } else {
    quit_confirmed_ = true;
  }
}

Vec3 EditorApp::spawn_point() const { return camera_.position() + camera_.forward() * kSpawnDistance; }

void EditorApp::frame_selection() {
  std::vector<editor_logic::Sphere> spheres;
  for (const ObjectId id : session_->selected().ids()) {
    for (const int part : framed_parts(*session_, id)) {
      editor_logic::Sphere sphere;
      object_extent(session_->scene(), session_->preview_desc(), part, sphere.center, sphere.radius);
      spheres.push_back(sphere);
    }
  }
  if (spheres.empty()) return;
  const editor_logic::Sphere all = editor_logic::enclosing(spheres);
  camera_.frame(all.center, all.radius);
}

std::optional<Vec3> EditorApp::sculpt_at(float x, float y, float seconds) {
  const ObjectId terrain = session_->selection();
  const Ray ray = viewport_->ray_at(x, y);
  const auto point = session_->terrain_hit(terrain, to_vec3(ray.position), normalize(to_vec3(ray.direction)));
  if (!point) return point;
  if (seconds <= 0.0f) return point;  // the brush is over the ground, not held on it
  if (!stroke_started_) {
    session_->document().checkpoint();  // one undo step per stroke
    stroke_started_ = true;
  }
  apply_terrain_brush(terrain, *point, seconds);
  return point;
}

void EditorApp::paint_layer_at(ObjectId terrain, Vec3 point, float seconds) {
  const LayerBrush brush{0.0f,
                         0.0f,
                         terrain_tool_.radius,
                         strength_for(terrain_tool_.layer_strength, seconds),
                         terrain_tool_.falloff,
                         terrain_tool_.layer,
                         ++layer_brush_steps_};
  session_->paint_layer(terrain, point, brush);
}

void EditorApp::apply_terrain_brush(ObjectId terrain, Vec3 point, float seconds) {
  if (terrain_tool_.painting && session_->terrain_layers(terrain) != nullptr) {
    paint_layer_at(terrain, point, seconds);
    return;
  }
  if (terrain_tool_.painting) {
    session_->paint_terrain(terrain, point, terrain_tool_.radius, terrain_tool_.strength * seconds, terrain_tool_.tint);
    return;
  }
  // Shift digs with Raise and piles up with Lower.
  const SculptMode mode = keyboard::shift_down() ? editor_logic::reversed(terrain_tool_.mode) : terrain_tool_.mode;
  const float amount = editor_logic::brush_amount(mode, terrain_tool_.strength, seconds);
  session_->sculpt_terrain(terrain, point, terrain_tool_.radius, amount, mode);
}

}  // namespace redgem
