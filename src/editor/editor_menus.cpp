// Part of EditorApp: the menu bar.

#include "editor/editor_app.hpp"

#include <imgui.h>

#include "app/user_settings.hpp"
#include "core/log.hpp"
#include "core/platform.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/scene_viewport.hpp"
#include "editor/ui/brand_mark.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/style.hpp"

namespace redgem {
namespace {

using namespace editor_config;

constexpr const char* kNoBuilds = "editor.menu.no_builds";

// Saved for this user (not in the game): which card draws the editor and the games it starts.
struct GpuOption {
  GpuChoice choice;
  const char* label;  // the key of its text
};
constexpr GpuOption kGpuOptions[] = {
    {GpuChoice::Auto, "editor.gpu.automatic"},
    {GpuChoice::Dedicated, "editor.gpu.dedicated"},
    {GpuChoice::Integrated, "editor.gpu.integrated"},
};

void choose_gpu(UserSettings settings, GpuChoice choice) {
  settings.gpu = choice;
  std::string error;
  if (write_user_settings(user_settings_file(), settings, error)) {
    log::info(std::string("graphics card setting: ") + gpu_choice_name(choice) +
              " (used the next time the editor or a game starts)");
  } else {
    log::error("cannot save the setting: " + error);
  }
}

}  // namespace

void EditorApp::draw_menu_bar() {
  if (!ImGui::BeginMainMenuBar()) return;
  ui::draw_brand();
  ui::menu(tr("editor.menu.file"), [this] { draw_file_menu(); });
  ui::menu(tr("editor.menu.edit"), [this] { draw_edit_menu(); });
  ui::menu(tr("editor.menu.view"), [this] { draw_view_menu(); });
  ui::menu(tr("editor.menu.game_object"), [this] { draw_game_object_menu(); }, editing());
  ui::menu(tr("editor.menu.help"), [this] { draw_help_menu(); });
  ImGui::EndMainMenuBar();
}

void EditorApp::draw_game_object_menu() {
  ui::PanelContext context = panel_context();
  ui::draw_create_menu(context);
}

void EditorApp::draw_help_menu() {
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_KEYBOARD, "editor.menu.keyboard_shortcuts"))) shortcuts_open_ = true;
}

void EditorApp::draw_file_menu() {
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_FILE_CIRCLE_PLUS, "editor.menu.new_game")))
    request_exit(EditorExit::OpenHub);
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_FOLDER_OPEN, "editor.menu.open_game"))) request_exit(EditorExit::OpenHub);
  ImGui::Separator();
  draw_game_file_items();
  ImGui::Separator();
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_RIGHT_FROM_BRACKET, "editor.menu.quit"))) request_exit(EditorExit::Quit);
}

// What the File menu offers for the game being edited.
void EditorApp::draw_game_file_items() {
  draw_scene_items();
  if (ImGui::MenuItem(tr("editor.menu.reload_scripts"), nullptr, false, !editing())) reload_scripts();
  ImGui::Separator();
  ui::menu(
      ui::icon_label(ICON_FA_BOX_ARCHIVE, "editor.menu.build_game"), [this] { draw_build_targets(); }, build_offered());
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_LIST_CHECK, "editor.menu.check_game"), nullptr, false,
                      editing() && check_))
    check_game();
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_FOLDER, "editor.menu.show_game_folder")))
    platform::open_in_system(session_->game_dir());
}

// The File menu's scene commands: what the open scene is saved as, and which scene is open.
void EditorApp::draw_scene_items() {
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_FLOPPY_DISK, "editor.menu.save_scene"), tr(kKeysSave), false, editing()))
    save();
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_COPY, "editor.menu.save_scene_as"), nullptr, false, editing()))
    ask_scene_name(SceneNameDialog::SaveAs);
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_MAP, "editor.menu.new_scene"), nullptr, false, editing()))
    ask_scene_name(SceneNameDialog::NewScene);
  ui::menu(
      ui::icon_label(ICON_FA_FOLDER_OPEN, "editor.menu.open_scene"), [this] { draw_open_scene_items(); }, editing());
}

// Every scene of the game, the open one checked.
void EditorApp::draw_open_scene_items() {
  const std::string open = session_->scene_name();
  for (const std::string& scene : files_.scenes) {
    if (ImGui::MenuItem(scene.c_str(), nullptr, scene == open)) open_scene_after_note(scene);
  }
}

void EditorApp::draw_build_targets() {
  if (builds_.empty()) ImGui::TextColored(ui::muted_color(), "%s", tr(kNoBuilds));
  for (const BuildChoice& choice : builds_) {
    if (ImGui::MenuItem(choice.label.c_str())) start_build(choice);
  }
}

void EditorApp::draw_edit_menu() {
  draw_undo_items();
  ImGui::Separator();
  draw_selection_items();
  ImGui::Separator();
  ui::menu(ui::icon_label(ICON_FA_MICROCHIP, "editor.menu.graphics_card"), [this] { draw_graphics_card_menu(); });
  if (ImGui::MenuItem(tr("editor.preferences.title"))) open_preferences();
}

void EditorApp::draw_undo_items() {
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_ROTATE_LEFT, "editor.menu.undo"), tr(kKeysUndo), false, undo_offered()))
    session_->undo();
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_ROTATE_RIGHT, "editor.menu.redo"), tr(kKeysRedo), false, redo_offered()))
    session_->redo();
}

bool EditorApp::undo_offered() const { return editing() && session_->document().can_undo(); }
bool EditorApp::redo_offered() const { return editing() && session_->document().can_redo(); }

void EditorApp::draw_selection_items() {
  const bool has_selection = session_->selection() != kNoObject;
  draw_clipboard_items();
  if (ImGui::MenuItem(ui::duplicate_label(), tr(kKeysDuplicate), false, selection_editable())) {
    session_->duplicate_selection();
  }
  if (ImGui::MenuItem(ui::delete_label(), tr(kKeysDelete), false, selection_editable())) session_->delete_selection();
  ImGui::Separator();
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_EXPAND, "editor.menu.frame_selection"), tr(kKeysFrame), false,
                      has_selection))
    frame_selection();
}

void EditorApp::draw_clipboard_items() {
  if (ImGui::MenuItem(ui::cut_label(), tr(kKeysCut), false, selection_editable())) cut_selection();
  if (ImGui::MenuItem(ui::copy_label(), tr(kKeysCopy), false, selection_editable())) copy_selection();
  if (ImGui::MenuItem(ui::paste_label(), tr(kKeysPaste), false, editing())) paste();
  if (ImGui::MenuItem(ui::paste_into_label(), tr(kKeysPasteInto), false, selection_editable())) {
    paste_into(session_->selection());
  }
  ImGui::Separator();
}

bool EditorApp::selection_editable() const { return editing() && session_->selection() != kNoObject; }

void EditorApp::draw_view_menu() {
  ImGui::MenuItem(ui::icon_label(ICON_FA_LIST, "editor.menu.hierarchy_panel"), tr(kKeysHierarchy), &panels_.hierarchy);
  ImGui::MenuItem(ui::icon_label(ICON_FA_TABLE_COLUMNS, "editor.menu.side_panel"), tr(kKeysSidePanel), &panels_.side);
  ImGui::MenuItem(ui::icon_label(ICON_FA_TERMINAL, "editor.menu.bottom_panels"), tr(kKeysBottomPanel), &panels_.bottom);
  draw_side_tab_items();
  draw_physics_debug_menu();
  ImGui::Separator();
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_CODE, "editor.menu.focus_on_code"))) panels_ = {false, false, false};
  if (ImGui::MenuItem(ui::icon_label(ICON_FA_TABLE_COLUMNS, "editor.menu.show_all_panels"))) panels_ = {};
}

// The right panel's two tabs: picking one shows it (and the panel).
void EditorApp::draw_side_tab_items() {
  const char* agent = ui::icon_label(ICON_FA_WAND_MAGIC, "editor.menu.agent_panel");
  if (ImGui::MenuItem(agent, nullptr, side_shows(ui::SideTab::Agent))) show_side_tab(ui::SideTab::Agent);
  const char* inspect = ui::icon_label(ICON_FA_MAGNIFYING_GLASS, "editor.menu.inspect_panel");
  if (ImGui::MenuItem(inspect, nullptr, side_shows(ui::SideTab::Inspect))) show_side_tab(ui::SideTab::Inspect);
}

void EditorApp::draw_physics_debug_menu() {
  ImGui::Separator();
  ImGui::MenuItem(tr("editor.menu.npc_gizmos"), nullptr, &npc_gizmos_);
  ImGui::MenuItem(tr("editor.menu.physics_colliders"), nullptr, &physics_debug_, session_->runtime() != nullptr);
  const bool showing = physics_debug_ && session_->runtime() != nullptr;
  if (!showing) return;
  ImGui::TextDisabled("%s", tr("editor.scene.physics_legend"));
  const bool limited = game_view_ && game_view_->physics_debug_truncated();
  if (limited) ImGui::TextColored(ui::warning_color(), "%s", tr("editor.scene.physics_limit"));
}

void EditorApp::draw_graphics_card_menu() {
  const UserSettings settings = read_user_settings(user_settings_file());
  for (const GpuOption& option : kGpuOptions) {
    if (ImGui::MenuItem(tr(option.label), nullptr, settings.gpu == option.choice)) choose_gpu(settings, option.choice);
  }
  ImGui::Separator();
  ImGui::TextColored(ui::muted_color(), "%s", tr("editor.gpu.next_start"));
}

}  // namespace redgem
