// Inspector card of a prefab placement (docs/prefabs.md#overrides): the file it comes from and
// what it overrides, with revert for one field or all, apply to the file and unpack. Each one is
// an undo step (editor_session_overrides.cpp).

#include <string>
#include <vector>

#include "core/log.hpp"
#include "core/translations.hpp"
#include "editor/inspector_logic.hpp"
#include "editor/ui/inspector_cards.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/style.hpp"
#include "scene/props.hpp"

namespace redgem::ui::inspector {
namespace {

using prefab_instances::Field;

constexpr const char* kApplyPopup = "apply_prefab";
constexpr const char* kUnpackPopup = "unpack_prefab";
constexpr float kQuestionWidthEms = 22.0f;  // how wide a confirm question wraps, in font heights

// Shows why a change was refused; true when it was made.
bool done(bool made, const std::string& error) {
  if (!made) log::error(error);
  return made;
}

void draw_file(const PropertyMap& props) {
  property_label(tr("editor.inspector.prefab.file"));
  ImGui::TextUnformatted(get_string(props, props::kPrefabFile).value_or("").c_str());
}

std::string row_of(const Field& field, const std::string& placement_name) {
  return inspector_logic::override_row(field.path.empty() ? placement_name : field.path, field.name, field.value);
}

// One overridden field with its revert button; true when it was reverted (the list is stale).
bool draw_field(EditorSession& session, int index, const Field& field) {
  ImGui::PushID((field.path + "\n" + field.name).c_str());
  const bool reverted = icon_button(ICON_FA_ROTATE_LEFT, tr("editor.inspector.prefab.revert"));
  ImGui::PopID();
  ImGui::SameLine();
  ImGui::TextUnformatted(row_of(field, session.document().node(index).name).c_str());
  if (!reverted) return false;
  std::string error;
  return done(session.revert_prefab_field(index, field.path, field.name, error), error);
}

// The overridden fields, one per row; false when one was reverted and the rest must wait a frame.
bool draw_fields(EditorSession& session, int index, const std::vector<Field>& fields) {
  if (fields.empty()) ImGui::TextColored(muted_color(), "%s", tr("editor.inspector.prefab.no_overrides"));
  for (const Field& field : fields) {
    if (draw_field(session, index, field)) return false;
  }
  return true;
}

void draw_revert_all(EditorSession& session, int index, bool any) {
  ImGui::BeginDisabled(!any);
  const bool clicked = ImGui::Button(icon_label(ICON_FA_ROTATE_LEFT, "editor.inspector.prefab.revert_all"));
  ImGui::EndDisabled();
  if (!clicked) return;
  std::string error;
  done(session.revert_prefab_field(index, {}, {}, error), error);  // (no part, no field: every override)
}

// A button that asks before `act` runs: `question` in a popup with a confirm button. True when
// `act` ran.
template <typename Act>
bool confirmed_button(const char* popup_id, const char* icon, const char* label_key, const char* question, Act act) {
  if (ImGui::Button(icon_label(icon, label_key))) ImGui::OpenPopup(popup_id);
  bool acted = false;
  popup(popup_id, [&] {
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * kQuestionWidthEms);
    ImGui::TextUnformatted(question);
    ImGui::PopTextWrapPos();
    const bool confirmed = ImGui::Button(tr(label_key));
    ImGui::SameLine();
    if (ImGui::Button(tr("editor.command.cancel"))) ImGui::CloseCurrentPopup();
    if (!confirmed) return;
    acted = act();
    ImGui::CloseCurrentPopup();
  });
  return acted;
}

bool apply_to_file(EditorSession& session, int index) {
  std::string error;
  return done(session.apply_prefab(index, error), error);
}

bool unpack(EditorSession& session, int index) {
  std::string error;
  return done(session.unpack_prefab(index, error) != kNoObject, error);
}

// False when the placement was unpacked: the object the Inspector shows is gone.
bool draw_apply_and_unpack(EditorSession& session, int index) {
  confirmed_button(kApplyPopup, ICON_FA_FILE_EXPORT, "editor.inspector.prefab.apply",
                   tr("editor.inspector.prefab.apply_question"), [&] { return apply_to_file(session, index); });
  ImGui::SameLine();
  return !confirmed_button(kUnpackPopup, ICON_FA_LINK_SLASH, "editor.inspector.prefab.unpack",
                           tr("editor.inspector.prefab.unpack_question"), [&] { return unpack(session, index); });
}

}  // namespace

bool draw_prefab(PanelContext& context, int index) {
  EditorSession& session = context.session;
  if (!session.is_placement(index)) return true;
  if (!component_header(ICON_FA_CUBES, tr("editor.inspector.prefab.title"))) return true;
  draw_file(session.document().node(index).props);
  std::string error;
  const std::vector<Field> fields = session.prefab_fields(index, error);
  if (!error.empty()) ImGui::TextColored(warning_color(), "%s", error.c_str());
  if (!draw_fields(session, index, fields)) return true;
  draw_revert_all(session, index, !fields.empty() || !error.empty());  // (also clears unreadable ones)
  return draw_apply_and_unpack(session, index);
}

}  // namespace redgem::ui::inspector
