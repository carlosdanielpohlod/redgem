// Part of EditorSession: a prefab placement's overrides, as the Inspector shows and changes them
// (editor/prefab_instances.hpp). Each change is one undo step, and the view is made again.

#include <exception>

#include "editor/editor_session.hpp"

namespace redgem {

bool EditorSession::is_placement(ObjectId id) const { return prefab_instances::is_placement(document_, id); }

std::vector<prefab_instances::Field> EditorSession::prefab_fields(ObjectId placement, std::string& error) const {
  try {
    return prefab_instances::fields(document_, placement);
  } catch (const std::exception& problem) {  // (overrides written by hand that cannot be read)
    error = problem.what();
    return {};
  }
}

bool EditorSession::can_change_placement(ObjectId placement, std::string& error) const {
  if (!can_edit(placement)) {
    error = "stop the game to change a placement's overrides";
    return false;
  }
  if (is_placement(placement)) return true;
  error = "the object is not a prefab placement";
  return false;
}

bool EditorSession::revert_prefab_field(ObjectId placement, const std::string& path, const std::string& name,
                                        std::string& error) {
  if (!can_change_placement(placement, error)) return false;
  if (!prefab_instances::revert(document_, placement, path, name, error)) return false;
  refresh_preview();
  return true;
}

bool EditorSession::apply_prefab(ObjectId placement, std::string& error) {
  if (!can_change_placement(placement, error)) return false;
  if (!prefab_instances::apply(document_, placement, game_dir_, error)) return false;
  refresh_preview();  // (the file changed: every placement of it shows what was applied)
  return true;
}

ObjectId EditorSession::unpack_prefab(ObjectId placement, std::string& error) {
  if (!can_change_placement(placement, error)) return kNoObject;
  const int root = prefab_instances::unpack(document_, placement, game_dir_, error);
  if (root == kNoIndex) return kNoObject;
  refresh_preview();
  select(root);
  return root;
}

}  // namespace redgem
