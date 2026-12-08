#include "editor/editor_session.hpp"

#include <algorithm>
#include <utility>

#include "app/game_settings.hpp"
#include "app/terrain_files.hpp"
#include "core/log.hpp"
#include "editor/editor_logic.hpp"
#include "scene/props.hpp"
#include "script/script_naming.hpp"

namespace redgem {
namespace {

constexpr float kTerrainRayReach = 2000.0f;  // meters a ray is followed looking for the ground

std::vector<ObjectId> collision_layer_targets(const SceneDocument& document, const std::vector<ObjectId>& objects,
                                              const std::string& name) {
  std::vector<ObjectId> changed;
  for (const auto id : objects) {
    if (!document.has_node(id)) continue;
    const auto& props = document.node(id).props;
    const bool eligible = inspector_logic::has_physics(props);
    if (eligible && inspector_logic::collision_layer_changes(props, name)) changed.push_back(id);
  }
  return changed;
}

}  // namespace

EditorSession::EditorSession(std::filesystem::path game_dir, SceneDocument document)
    : game_dir_(std::move(game_dir)), prefab_limits_(read_prefab_limits(game_dir_)), document_(std::move(document)) {}

bool EditorSession::set_collision_layer(const std::vector<ObjectId>& objects, const std::string& name) {
  if (!editing() || !collision_layers_.find(name)) return false;
  const auto changed = collision_layer_targets(document_, objects, name);
  if (changed.empty()) return false;
  const auto value = inspector_logic::collision_layer_value(name);
  document_.checkpoint();
  for (const auto id : changed) {
    if (value)
      document_.set_prop(id, props::kLayer, *value, false);
    else
      document_.remove_prop(id, props::kLayer, false);
  }
  refresh_preview();
  return true;
}

const Scene& EditorSession::scene() const {
  if (runtime_) return runtime_->scene();
  return pose_ ? posed_ : preview_;
}

void EditorSession::refresh_preview() {
  follow_terrain_layers();
  prefab_preview_.rebuild(document_.desc(), game_dir_, prefab_limits_);
  Scattered scenery = std::move(preview_.scattered());  // (laid by scripts, not made from the document)
  preview_ = Scene::from_desc(preview_desc());
  keep_scenery(std::move(scenery));
  selection_.keep_below(document_.node_count());
  show_pose();
}

void EditorSession::follow_terrain_layers() {
  document_.relink_terrain_layers();
  for (const std::string& name : document_.missing_terrain_layers()) hold_layers_named(name);
}

void EditorSession::hold_layers_named(const std::string& name) {
  if (unreadable_layers_.count(name) != 0) return;
  std::string error;
  auto layers = read_terrain_files(game_dir_, name, TerrainReading::WeightsAndPictures, error);
  if (!layers) {
    log::warning("ground layers '" + name + "' cannot be read: " + error);
    unreadable_layers_.insert(name);
    return;
  }
  document_.hold_terrain_layers(std::move(*layers));
}

void EditorSession::refresh_node(ObjectId node) {
  if (!document_.has_node(node)) return refresh_preview();
  if (!prefab_preview_.refresh(document_.desc(), node)) return refresh_preview();
  preview_.refresh_from_desc(preview_desc(), node);
  show_pose();
}

std::vector<int> EditorSession::selected_roots() const {
  return top_level_of(selection_.ids(), document_.desc().nodes);
}

void EditorSession::select(ObjectId id) { selection_.set(authored_object(id)); }

std::vector<ObjectId> EditorSession::known(const std::vector<ObjectId>& ids) const {
  std::vector<ObjectId> objects;
  for (const ObjectId id : ids) {
    const auto authored = authored_object(id);
    if (authored != kNoObject) objects.push_back(authored);
  }
  return objects;
}

void EditorSession::select_all(const std::vector<ObjectId>& ids) { selection_.set_all(known(ids)); }

void EditorSession::add_to_selection(const std::vector<ObjectId>& ids) { selection_.add_all(known(ids)); }

void EditorSession::click_select(ObjectId id, ClickMode mode, const std::vector<ObjectId>& order) {
  id = authored_object(id);
  if (!document_.has_node(id)) return select(kNoObject);
  selection_.click(id, mode, order);
}

void EditorSession::select_by_name(const std::string& name) { select(document_.desc().find_node(name)); }

std::vector<std::string> EditorSession::selected_names() const { return names_of(selection_.ids()); }

std::vector<std::string> EditorSession::names_of(const std::vector<ObjectId>& ids) const {
  std::vector<std::string> names;
  names.reserve(ids.size());
  for (const ObjectId id : ids) names.push_back(document_.node(id).name);
  return names;
}

void EditorSession::select_by_names(const std::vector<std::string>& names) {
  std::vector<ObjectId> ids;
  ids.reserve(names.size());
  for (const std::string& name : names) ids.push_back(document_.desc().find_node(name));
  select_all(ids);
}

void EditorSession::refresh_and_reselect(const std::vector<std::string>& names) {
  refresh_preview();
  select_by_names(names);  // indices may have shifted; names are unique
}

void EditorSession::duplicate_selection() {
  if (!can_edit_selection()) return;
  const std::vector<int> copies = document_.duplicate(selected_roots());
  refresh_preview();
  select_all(copies);
}

void EditorSession::delete_selection() {
  if (!can_edit_selection()) return;
  document_.remove(selected_roots());
  selection_.clear();
  refresh_preview();
}

std::optional<std::vector<std::uint8_t>> EditorSession::copy_selection(std::string& error) {
  if (selection_.empty()) return std::nullopt;
  const auto roots = selected_roots();
  return document_.copy_nodes(roots, error, placement_worlds(roots));
}

std::optional<std::vector<std::uint8_t>> EditorSession::cut_selection(std::string& error) {
  if (!can_edit_selection()) return std::nullopt;
  std::optional<std::vector<std::uint8_t>> copied = copy_selection(error);
  if (copied) delete_selection();  // (nothing is lost when it could not be copied)
  return copied;
}

bool EditorSession::paste(const std::vector<std::uint8_t>& copied, ObjectId parent, std::string& error) {
  if (!editing() || !valid_parent(parent)) return false;
  const std::string parent_name = parent == kNoObject ? "" : document_.node(parent).name;
  const Transform parent_world = parent == kNoObject ? Transform{} : preview_.world_transform(parent);
  const std::vector<int> pasted = document_.paste_nodes(copied, kNoIndex, error);
  if (pasted.empty()) return false;
  place_pasted(pasted, parent_name, parent_world);
  return true;
}

ObjectId EditorSession::paste_parent() const {
  const ObjectId selected = selection();
  return selected == kNoObject ? kNoObject : document_.node(selected).parent;
}

void EditorSession::set_roots_axis(inspector_logic::TransformPart part, int axis, float value, float min_scale) {
  if (!can_edit_selection()) return;
  for (const int id : selected_roots()) {
    document_.set_local(id, inspector_logic::with_axis(document_.node(id).local, part, axis, value, min_scale), false);
    refresh_node(id);
  }
}

void EditorSession::place_in_world(ObjectId id, const Transform& world) {
  if (!can_edit(id)) return;
  const Transform local = relative_to(authored_parent_world(id), world);
  document_.set_local(id, local, false);
  refresh_node(id);
}

bool EditorSession::is_terrain(ObjectId id) const { return document_.terrain_grid(id).has_value(); }

std::optional<Vec3> EditorSession::terrain_hit(ObjectId terrain, Vec3 origin, Vec3 direction) const {
  const auto grid = document_.terrain_grid(terrain);
  if (!grid) return std::nullopt;
  const Transform world = preview_.world_transform(terrain);
  const Vec3 local_origin = editor_logic::to_local(world, origin);
  const Vec3 local_direction = normalize(editor_logic::to_local(world, origin + direction) - local_origin);
  const MeshDesc& mesh = document_.desc().meshes[static_cast<std::size_t>(document_.node(terrain).mesh)];
  const PrimitiveDesc& ground = mesh.primitives.front();
  const auto hit = terrain_raycast(ground, *grid, local_origin, local_direction, kTerrainRayReach);
  if (!hit) return std::nullopt;
  return editor_logic::to_world(world, *hit);
}

bool EditorSession::sculpt_terrain(ObjectId terrain, Vec3 world_point, float radius, float amount, SculptMode mode) {
  if (!can_sculpt(terrain)) return false;
  // A scaled terrain: the brush is in meters of the world, the grid in its own.
  const TerrainBrush brush =
      editor_logic::local_brush(preview_.world_transform(terrain), world_point, radius, amount, mode);
  if (!document_.sculpt_terrain(terrain, brush)) return false;
  // Its vertices reach the renderer as a changed mesh; of its object, nothing else changed.
  refresh_node(terrain);
  return true;
}

bool EditorSession::paint_terrain(ObjectId terrain, Vec3 world_point, float radius, float amount, Color tint) {
  if (!can_sculpt(terrain)) return false;
  auto brush =
      editor_logic::local_brush(preview_.world_transform(terrain), world_point, radius, amount, SculptMode::Smooth);
  brush.amount = amount;
  return document_.paint_terrain(terrain, brush, tint);
}

const TerrainLayers* EditorSession::terrain_layers(ObjectId terrain) const { return document_.terrain_layers(terrain); }

bool EditorSession::paint_layer(ObjectId terrain, Vec3 world_point, LayerBrush brush) {
  const TerrainLayers* layers = document_.terrain_layers(terrain);
  if (!can_sculpt(terrain) || layers == nullptr || layers->layers.empty()) return false;
  // (A layer chosen on another terrain with more layers is this one's last.)
  brush.layer = std::clamp(brush.layer, 0, static_cast<int>(layers->layers.size()) - 1);
  const TerrainBrush local =
      editor_logic::local_brush(preview_.world_transform(terrain), world_point, brush.radius, 0.0f, SculptMode::Smooth);
  brush.x = local.x;
  brush.z = local.z;
  brush.radius = local.radius;
  return document_.paint_layer(terrain, brush);
}

void EditorSession::reparent(ObjectId child, ObjectId parent) {
  if (!can_edit(child) || !valid_parent(parent)) return;
  const auto selected = selected_names();
  const Transform world = placement_world(child);
  const Transform local = parent == kNoObject ? world : relative_to(preview_.world_transform(parent), world);
  const bool moves = document_.node(child).parent != parent;
  const int moved = document_.reparent(child, parent, true, &local);
  if (moves) unhang(moved);
  refresh_and_reselect(selected);
}

void EditorSession::reparent_selection(ObjectId parent) {
  if (!can_edit_selection() || !valid_parent(parent)) return;
  const auto selected = selected_names();
  const std::string parent_name = parent == kNoObject ? "" : document_.node(parent).name;
  const Transform parent_world = parent == kNoObject ? Transform{} : preview_.world_transform(parent);
  const auto roots = selected_roots();
  const auto locals = locals_under(roots, parent_world);
  document_.checkpoint();
  move_roots(names_of(roots), parent_name, locals);
  document_.drop_checkpoint_if_unchanged();
  refresh_and_reselect(selected);
}

void EditorSession::attach_script(ObjectId id, const std::string& file) {
  if (!can_edit(id)) return;
  std::vector<std::string> scripts =
      split_script_list(get_string(document_.node(id).props, props::kScript).value_or(""));
  if (std::find(scripts.begin(), scripts.end(), file) != scripts.end()) return;
  scripts.push_back(file);
  document_.set_prop(id, props::kScript, join_script_list(scripts));
  refresh_preview();
}

void EditorSession::undo() {
  if (!editing()) return;
  const std::vector<std::string> selected = selected_names();
  if (document_.undo()) refresh_and_reselect(selected);
}

void EditorSession::redo() {
  if (!editing()) return;
  const std::vector<std::string> selected = selected_names();
  if (document_.redo()) refresh_and_reselect(selected);
}

}  // namespace redgem
