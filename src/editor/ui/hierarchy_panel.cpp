#include <imgui.h>
#include "editor/ui/dpi.hpp"
#include <imgui_stdlib.h>

#include <algorithm>

#include "core/string_helpers.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/editor_logic.hpp"
#include "editor/ui/hierarchy_rows.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/panels.hpp"
#include "editor/ui/style.hpp"

namespace redgem::ui {
namespace {

using namespace editor_config;
using namespace hierarchy;

constexpr float kRootDropMinHeight = 40.0f;  // pixels: the empty space below the tree is never smaller
constexpr float kRootDropMinWidth = 1.0f;    // ImGui refuses zero-sized buttons
constexpr const char* kCreatePopup = "create";
constexpr const char* kEmptySpaceMenu = "empty_menu";
constexpr const char* kSearchId = "##search";
constexpr const char* kTreeId = "tree";
constexpr const char* kEmptySpaceId = "##empty";

void draw_tree(PanelContext& context, int index, HierarchyResult& result, Pending& pending) {
  const NodeDesc& node = context.session.document().node(index);
  ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen;
  if (node.children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
  // Keyed by name (unique in the editor) so open/closed state follows objects when indices shift.
  ImGui::PushID(node.name.c_str());
  if (draw_row(context, index, flags, result, pending)) {
    // Copy: actions are deferred, but keep the loop independent of the document anyway.
    const std::vector<int> children = context.session.document().node(index).children;
    for (const int child : children) draw_tree(context, child, result, pending);
    ImGui::TreePop();
  }
  ImGui::PopID();
}

// What each kind of pending edit does, in Pending::Kind's order.
void apply_nothing(PanelContext& /*context*/, const Pending& /*pending*/) {}

// The object whose menu was used, with the rest of the selection when it is part of it.
void select_target(EditorSession& session, int target) {
  if (!session.selected().contains(target)) session.select(target);
}

void apply_duplicate(PanelContext& context, const Pending& pending) {
  select_target(context.session, pending.target);
  context.session.duplicate_selection();
}

void apply_delete(PanelContext& context, const Pending& pending) {
  select_target(context.session, pending.target);
  context.session.delete_selection();
}

// A row of the selection dragged takes the whole selection along.
void apply_reparent(PanelContext& context, const Pending& pending) {
  if (context.session.selected().contains(pending.target)) return context.session.reparent_selection(pending.parent);
  context.session.reparent(pending.target, pending.parent);
}

// A press waits, and the button was let go.
bool press_ends(const GroupPress& press) {
  return press.row != kNoObject && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
}

// A press that waited for the button (see GroupPress) is a click when the button is up and the
// row was not dragged.
void finish_press(PanelContext& context) {
  GroupPress& press = context.state.hierarchy.press;
  if (!press_ends(press)) return;
  const ObjectId clicked = press.finish();
  if (clicked != kNoObject) context.session.select(clicked);
}

void apply_attach_script(PanelContext& context, const Pending& pending) {
  context.session.attach_script(pending.target, pending.file);
  context.session.select(pending.target);
}

void apply_import_model(PanelContext& context, const Pending& pending) {
  import_model(context.session, pending.file, context.spawn_point, pending.parent);
}

void apply_place_prefab(PanelContext& context, const Pending& pending) {
  place_prefab(context.session, pending.file, context.spawn_point, pending.parent);
}

using ApplyPending = void (*)(PanelContext&, const Pending&);
constexpr ApplyPending kApplyPending[] = {apply_nothing,       apply_duplicate,    apply_delete,      apply_reparent,
                                          apply_attach_script, apply_import_model, apply_place_prefab};

void apply(PanelContext& context, const Pending& pending) {
  kApplyPending[static_cast<std::size_t>(pending.kind)](context, pending);
}

// The "+" button and the search field.
void draw_search_bar(PanelContext& context) {
  ImGui::BeginDisabled(!context.session.editing());
  if (icon_button(ICON_FA_PLUS, tr("editor.hierarchy.create_tooltip"))) ImGui::OpenPopup(kCreatePopup);
  ImGui::EndDisabled();
  popup(kCreatePopup, [&context] { draw_create_menu(context); });
  ImGui::SameLine();
  ImGui::SetNextItemWidth(kFillWidth);
  const char* hint = icon_label(ICON_FA_MAGNIFYING_GLASS, "editor.hierarchy.search");
  ImGui::InputTextWithHint(kSearchId, hint, &context.state.hierarchy.filter);
}

// Every object, under its parent.
void draw_whole_tree(PanelContext& context, HierarchyResult& result, Pending& pending) {
  const SceneDocument& doc = context.session.document();
  for (int i = 0; i < doc.node_count(); ++i) {
    if (doc.node(i).parent == kNoIndex) draw_tree(context, i, result, pending);
  }
}

// A flat list of the objects whose name contains `wanted` (lowercase).
void draw_matches(PanelContext& context, const std::string& wanted, HierarchyResult& result, Pending& pending) {
  const SceneDocument& doc = context.session.document();
  for (int i = 0; i < doc.node_count(); ++i) {
    if (!editor_logic::name_contains(doc.node(i).name, wanted)) continue;
    ImGui::PushID(i);
    draw_row(context, i, ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen, result, pending);
    ImGui::PopID();
  }
}

// The whole tree, or a flat list of the objects whose name matches the search.
void draw_objects(PanelContext& context, HierarchyResult& result, Pending& pending) {
  const std::string& filter = context.state.hierarchy.filter;
  if (filter.empty()) {
    draw_whole_tree(context, result, pending);
  } else {
    draw_matches(context, lowered(filter), result, pending);
  }
}

// The empty space below the tree: drop here to move objects to the top level, click to deselect.
void draw_empty_space(PanelContext& context, HierarchyResult& result, Pending& pending) {
  const ImVec2 free = ImGui::GetContentRegionAvail();
  const ImVec2 size(std::max(free.x, ui::scaled(kRootDropMinWidth)), std::max(free.y, ui::scaled(kRootDropMinHeight)));
  if (ImGui::InvisibleButton(kEmptySpaceId, size)) context.session.select(kNoObject);
  accept_drops(kNoIndex, pending);
  if (!ImGui::BeginPopupContextItem(kEmptySpaceMenu)) return;
  ImGui::BeginDisabled(!context.session.editing());
  if (ImGui::MenuItem(paste_label())) result.clipboard = ClipboardCommand::PasteInto;  // at the top level
  ImGui::Separator();
  draw_create_menu(context);
  ImGui::EndDisabled();
  ImGui::EndPopup();
}

// What the rows asked for, once the tree is drawn (it changes indices).
void apply_after_drawing(PanelContext& context, const Pending& pending) {
  apply(context, pending);
  finish_press(context);
}

}  // namespace

HierarchyResult draw_hierarchy(PanelContext& context) {
  HierarchyResult result;
  Pending pending;
  ImGui::Begin(window_title(kHierarchyTitle, kHierarchyWindow));
  draw_search_bar(context);
  ImGui::Separator();
  ImGui::BeginChild(kTreeId);
  context.state.hierarchy.rows_drawn.clear();
  draw_objects(context, result, pending);
  context.state.hierarchy.rows.swap(context.state.hierarchy.rows_drawn);
  draw_empty_space(context, result, pending);
  ImGui::EndChild();
  ImGui::End();
  apply_after_drawing(context, pending);
  return result;
}

}  // namespace redgem::ui
