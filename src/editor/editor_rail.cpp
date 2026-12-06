// Part of EditorApp: the activity rail down the left side, the right panel's Agent and Inspect
// tabs, and the first-run callout that points at the Agent.

#include "editor/editor_app.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <cfloat>
#include <optional>
#include <string>
#include <utility>

#include "core/log.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/ui/dpi.hpp"
#include "editor/ui/palette.hpp"
#include "editor/ui/style.hpp"

namespace redgem {
namespace {

using namespace editor_config;
using namespace ui::palette;

constexpr const char* kRailId = "##rail";
constexpr float kTipRounding = 10.0f;         // pixels
constexpr ImVec2 kTipPadding{14.0f, 14.0f};   // pixels
constexpr ImVec2 kRightTopPivot{1.0f, 0.0f};  // a window placed by its top-right corner
constexpr int kRailStyleVars = 2;
constexpr float kBothSides = 2.0f;  // padding counted left and right
constexpr int kTipStyleVars = 3;
constexpr int kTipStyleColors = 2;
constexpr int kTipButtonColors = 3;
constexpr ImGuiWindowFlags kTipFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                       ImGuiWindowFlags_NoNav;

// The rail's buttons, top to bottom; a divider comes before the Agent's.
struct RailEntry {
  ui::RailItem item;
  const char* id;
  const char* icon;
  const char* label;  // the key of its name
};
constexpr RailEntry kRailEntries[] = {
    {ui::RailItem::Scene, "##rail_scene", ICON_FA_BARS_STAGGERED, "editor.rail.scene"},
    {ui::RailItem::Assets, "##rail_assets", ICON_FA_FOLDER, "editor.rail.assets"},
    {ui::RailItem::Changes, "##rail_changes", ICON_FA_CODE_BRANCH, "editor.rail.changes"},
    {ui::RailItem::Agent, "##rail_agent", ICON_FA_WAND_MAGIC, "editor.rail.agent"},
    {ui::RailItem::Inspect, "##rail_inspect", ICON_FA_MAGNIFYING_GLASS, "editor.rail.inspect"},
};

const RailEntry& rail_entry(ui::RailItem item) {
  for (const RailEntry& entry : kRailEntries) {
    if (entry.item == item) return entry;
  }
  return kRailEntries[0];
}

// The tab of the right panel a rail button opens, if it opens one.
std::optional<ui::SideTab> tab_of(ui::RailItem item) {
  if (item == ui::RailItem::Agent) return ui::SideTab::Agent;
  if (item == ui::RailItem::Inspect) return ui::SideTab::Inspect;
  return std::nullopt;
}

bool begin_rail() {
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, ui::scaled(kRailTop)));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, ui::scaled(kRailButtonGap)));
  const bool open =
      ImGui::BeginViewportSideBar(kRailId, ImGui::GetMainViewport(), ImGuiDir_Left, ui::scaled(kRailWidth), flags);
  ImGui::PopStyleVar(kRailStyleVars);
  ImGui::PopStyleColor();
  return open;
}

// The right panel's windows have no tab bar of their own: their tabs are drawn in them.
const ImGuiWindowClass& side_window_class() {
  static const ImGuiWindowClass kind = [] {
    ImGuiWindowClass made;
    made.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoTabBar;
    return made;
  }();
  return kind;
}

bool any_popup_open() { return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }

void push_tip_style() {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui::scaled(kTipRounding));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui::scaled(kTipPadding.x), ui::scaled(kTipPadding.y)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, kTip);
  ImGui::PushStyleColor(ImGuiCol_Text, kTipText);
}

void pop_tip_style() {
  ImGui::PopStyleColor(kTipStyleColors);
  ImGui::PopStyleVar(kTipStyleVars);
}

// "Got it", on the right of the callout's last row. True when clicked.
bool tip_button() {
  const char* label = tr("editor.tip.got_it");
  const float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * kBothSides;
  ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - width);
  ImGui::PushStyleColor(ImGuiCol_Button, kAccentDeep);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccent);
  ImGui::PushStyleColor(ImGuiCol_Text, kOnAccent);
  const bool clicked = ImGui::Button(label);
  ImGui::PopStyleColor(kTipButtonColors);
  return clicked;
}

}  // namespace

void EditorApp::draw_rail() {
  if (begin_rail()) {
    for (const RailEntry& entry : kRailEntries) {
      if (entry.item == ui::RailItem::Agent) ui::rail_divider();
      draw_rail_button(entry.item);
    }
  }
  ImGui::End();
}

void EditorApp::draw_rail_button(ui::RailItem item) {
  if (ui::rail_button(rail_entry(item).id, rail_look(item))) use_rail(item);
  ui::tooltip(tr(rail_entry(item).label));
}

ui::RailLook EditorApp::rail_look(ui::RailItem item) const {
  const RailEntry& entry = rail_entry(item);
  ui::RailLook look{entry.icon, tr(entry.label)};
  const std::optional<ui::SideTab> tab = tab_of(item);
  look.chosen = tab ? side_shows(*tab) : false;
  if (item == ui::RailItem::Agent) {
    look.accent = true;
    look.dot = !preferences_.agent_opened;
  }
  if (item == ui::RailItem::Changes) look.badge = changes_panel_->pending_changes();
  return look;
}

void EditorApp::use_rail(ui::RailItem item) {
  switch (item) {
    case ui::RailItem::Scene:
      return show_panel(panels_.hierarchy, kHierarchyWindow);
    case ui::RailItem::Assets:
      return show_panel(panels_.bottom, kProjectWindow);
    case ui::RailItem::Changes:
      return show_panel(panels_.bottom, kChangesWindow);
    case ui::RailItem::Agent:
      return show_side_tab(ui::SideTab::Agent);
    case ui::RailItem::Inspect:
      return show_side_tab(ui::SideTab::Inspect);
  }
}

void EditorApp::show_panel(bool& shown, const char* window) {
  shown = true;
  pending_focus_ = window;
}

void EditorApp::show_side_tab(ui::SideTab tab) {
  panels_.side = true;
  side_tab_ = tab;
  if (tab != ui::SideTab::Agent) return;
  remember_note(&EditorPreferences::agent_opened);
  agent_panel_->reopen_last();
}

void EditorApp::ask_agent_about_selection() {
  agent_panel_->attach_selection();
  agent_panel_->focus_input();
  show_side_tab(ui::SideTab::Agent);
}

// The Agent or the Inspector, whichever tab is chosen, in the same place on the right.
void EditorApp::draw_side_panel(ui::PanelContext& context) {
  if (agent_panel_->prompted()) remember_note(&EditorPreferences::agent_used);
  const auto header = [this] { draw_side_tabs(); };
  ImGui::SetNextWindowClass(&side_window_class());
  if (side_tab_ == ui::SideTab::Agent) {
    agent_panel_->draw(header);
  } else {
    ui::draw_inspector(context, header);
  }
  if (context.ask_agent) ask_agent_about_selection();
}

void EditorApp::draw_side_tabs() {
  side_tabs_ = ui::draw_side_tabs({side_tab_, !preferences_.agent_used});
  if (side_tabs_.clicked) show_side_tab(*side_tabs_.clicked);
}

bool EditorApp::agent_tab_drawn() const { return side_tabs_.agent_max.x > side_tabs_.agent_min.x; }

// Not dismissed yet, beside a tab that shows, and out of the way of any dialog or menu.
bool EditorApp::agent_tip_wanted() const {
  return !preferences_.agent_tip_dismissed && agent_tab_drawn() && !any_popup_open();
}

void EditorApp::draw_agent_tip() {
  agent_tip_drawn_ = agent_tip_wanted();
  if (!agent_tip_drawn_) return;
  const float width = ui::scaled(kTipWidth);
  const ImVec2 corner(side_tabs_.agent_min.x - ui::scaled(kTipArrow), side_tabs_.agent_min.y);
  ImGui::SetNextWindowPos(corner, ImGuiCond_Always, kRightTopPivot);
  ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, FLT_MAX));
  push_tip_style();
  if (ImGui::Begin(kAgentTipWindow, nullptr, kTipFlags)) draw_agent_tip_body();
  ImGui::End();
  pop_tip_style();
}

void EditorApp::draw_agent_tip_body() {
  ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());  // over the docked panels it points across
  ImGui::TextColored(kTipTitle, "%s", tr("editor.tip.title"));
  ImGui::TextWrapped("%s", tr("editor.tip.text"));
  ImGui::Spacing();
  if (tip_button()) dismiss_agent_tip();
  draw_agent_tip_arrow();
}

// A small triangle from the callout's edge to the Agent tab's middle.
void EditorApp::draw_agent_tip_arrow() {
  const float edge = side_tabs_.agent_min.x - ui::scaled(kTipArrow);
  const float middle = (side_tabs_.agent_min.y + side_tabs_.agent_max.y) * kHalf;
  const float half = ui::scaled(kTipArrow);
  ImGui::GetForegroundDrawList()->AddTriangleFilled(ImVec2(edge, middle - half), ImVec2(edge + half, middle),
                                                    ImVec2(edge, middle + half), ImGui::GetColorU32(kTip));
}

void EditorApp::dismiss_agent_tip() { remember_note(&EditorPreferences::agent_tip_dismissed); }

void EditorApp::remember_note(bool EditorPreferences::* note) {
  if (preferences_.*note) return;
  EditorPreferences values = preferences_;
  values.*note = true;
  std::string error;
  if (!write_editor_preferences(editor_preferences_file(), preferences_, values, error)) log::warning(error);
  preferences_.*note = true;  // (kept quiet for this session even when it could not be saved)
}

}  // namespace redgem
