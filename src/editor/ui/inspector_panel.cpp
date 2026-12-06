#include <imgui.h>

#include <cstddef>
#include <string>

#include "core/log.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/editor_logic.hpp"
#include "editor/inspector_logic.hpp"
#include "editor/ui/inspector_cards.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/palette.hpp"
#include "editor/ui/panels.hpp"
#include "editor/ui/style.hpp"
#include "scene/props.hpp"

namespace redgem::ui {
namespace {

using namespace editor_config;
using namespace inspector;

constexpr float kAddComponentWidth = 0.7f;  // of the panel width
constexpr const char* kAddComponentPopup = "add_component";
constexpr const char* kAskAgentId = "###ask_agent";
constexpr ImVec2 kAskAgentAlign{0.0f, 0.5f};  // its text reads from the left
constexpr float kAskAgentBorder = 1.0f;       // pixels
constexpr int kAskAgentColors = 4;
constexpr int kAskAgentVars = 2;

// What the Add Component button offers.
void draw_component_choices(PanelContext& context, int index) {
  EditorSession& session = context.session;
  menu(icon_label(ICON_FA_GEM, "editor.inspector.add.script"), [&context, index] { add_script_menu(context, index); });
  const bool no_physics = !inspector_logic::has_physics(session.document().node(index).props);
  const char* body_label = icon_label(ICON_FA_WEIGHT_HANGING, "editor.inspector.add.physics_body");
  menu(body_label, [&session, index] { add_body_menu(session, index); }, no_physics);
  if (ImGui::MenuItem(icon_label(ICON_FA_BULLSEYE, "editor.inspector.add.trigger"), nullptr, false, no_physics)) {
    set_or_remove(session, index, props::kTrigger, PropertyValue(true));
  }
  const bool no_joint = !inspector_logic::has_joint(session.document().node(index).props);
  menu(
      icon_label(ICON_FA_LINK, "editor.inspector.add.joint"), [&session, index] { add_joint_menu(session, index); },
      no_joint);
  menu(icon_label(ICON_FA_SLIDERS, "editor.inspector.add.property"),
       [&context, index] { add_property_menu(context, index); });
}

void draw_add_component(PanelContext& context, int index) {
  ImGui::Spacing();
  ImGui::Separator();
  ImGui::Spacing();
  const float available = ImGui::GetContentRegionAvail().x;
  const float width = available * kAddComponentWidth;
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + editor_logic::centered_start(available, width));
  if (ImGui::Button(icon_label(ICON_FA_PLUS, "editor.inspector.add_component"), ImVec2(width, 0.0f))) {
    ImGui::OpenPopup(kAddComponentPopup);
  }
  popup(kAddComponentPopup, [&context, index] { draw_component_choices(context, index); });
}

// What follows takes the window's last `height` pixels, when the window is taller than its content.
void keep_at_bottom(float height) {
  const float bottom = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - height;
  if (ImGui::GetCursorPosY() < bottom) ImGui::SetCursorPosY(bottom);
}

void push_ask_agent_style() {
  ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, kAskAgentAlign);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, kAskAgentBorder);
  ImGui::PushStyleColor(ImGuiCol_Button, palette::kAccentTab);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette::kAccentRail);
  ImGui::PushStyleColor(ImGuiCol_Border, palette::kAccentBorder);
  ImGui::PushStyleColor(ImGuiCol_Text, palette::kAccentText);
}

// A name as a label's text: "##" in it would end the text there and start the label's id.
std::string label_text(std::string name) {
  for (std::size_t at = name.find("##"); at != std::string::npos; at = name.find("##", at)) name.insert(at + 1, " ");
  return name;
}

// "Ask the Agent about <object>": the editor shows the Agent, the object attached.
void draw_ask_agent(PanelContext& context, int index) {
  const std::string name = context.session.document().node(index).name;
  const std::string label = std::string(ICON_FA_WAND_MAGIC "  ") +
                            tr("editor.inspector.ask_agent", {{"object", label_text(name)}}) + kAskAgentId;
  ImGui::Spacing();
  keep_at_bottom(ImGui::GetFrameHeight());
  push_ask_agent_style();
  if (ImGui::Button(label.c_str(), ImVec2(kFillWidth, 0.0f))) context.ask_agent = true;
  ImGui::PopStyleColor(kAskAgentColors);
  ImGui::PopStyleVar(kAskAgentVars);
}

// Where the running game has the object now.
void draw_live_transform(const Transform& world) {
  if (!component_header(ICON_FA_UP_DOWN_LEFT_RIGHT, tr("editor.inspector.transform.live_title"))) return;
  const Vec3 euler = quat_to_euler_degrees(world.rotation);
  property_label(tr("editor.inspector.transform.position"));
  ImGui::Text("%.2f  %.2f  %.2f", world.position.x, world.position.y, world.position.z);
  property_label(tr("editor.inspector.transform.rotation"));
  ImGui::Text("%.1f  %.1f  %.1f", euler.x, euler.y, euler.z);
}

void draw_runtime_view(EditorSession& session, int index) {
  const Scene& scene = session.scene();
  if (!scene.is_alive(index)) {
    ImGui::TextColored(muted_color(), "%s", tr("editor.inspector.destroyed_in_play"));
    return;
  }
  draw_live_transform(scene.world_transform(index));
  ImGui::Spacing();
  ImGui::TextColored(muted_color(), "%s", icon_label(ICON_FA_CIRCLE_INFO, "editor.inspector.stop_to_edit"));
}

// The selection as cards, one per component it has.
void draw_components(PanelContext& context, int index) {
  draw_header(context, index);
  draw_transform(context, index);
  if (!draw_prefab(context, index)) return;
  draw_mesh(context, index);
  draw_pose(context, index);
  draw_light(context, index);
  draw_camera(context, index);
  draw_terrain(context, index);
  draw_scripts(context, index);
  draw_physics(context, index);
  draw_joint(context, index);
  draw_wheel(context.session, index);
  draw_custom_props(context, index);
  draw_add_component(context, index);
}

// Widget IDs do not include the object: a text field being edited when another object gets
// selected still commits to the object it was showing (see inspector::text_field).
void draw_selection(PanelContext& context, int index) {
  EditorSession& session = context.session;
  if (session.editing()) {
    draw_components(context, index);
    draw_ask_agent(context, index);
  } else {
    ImGui::TextUnformatted(session.document().node(index).name.c_str());
    draw_runtime_view(session, index);
  }
}

// Several objects are selected, and can be edited together.
bool group_shown(EditorSession& session) { return session.selected().several() && session.editing(); }

}  // namespace

void open_script(ScriptWorkspace& scripts, const std::string& file_name) {
  std::string error;
  if (scripts.open(file_name, error) == nullptr) log::error(error);
}

void draw_inspector(PanelContext& context, const std::function<void()>& header) {
  const bool shown = ImGui::Begin(window_title(kInspectorTitle, kInspectorWindow));
  if (shown && header) header();
  const ObjectId index = context.session.selection();
  if (index == kNoObject) {
    if (!draw_asset_settings(context))
      ImGui::TextColored(muted_color(), "%s", icon_label(ICON_FA_ARROW_POINTER, "editor.inspector.nothing_selected"));
  } else if (group_shown(context.session)) {
    draw_group(context);
  } else {
    draw_selection(context, index);
  }
  ImGui::End();
}

}  // namespace redgem::ui
