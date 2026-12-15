// A scene's objects, made out of what a file describes.

#include <algorithm>

#include "scene/props.hpp"
#include "scene/scene.hpp"

namespace redgem {
namespace {

// Where a node is in the tree.
GameObject placed_object(const NodeDesc& node, ObjectId id) {
  GameObject object;
  object.id = id;
  object.name = node.name;
  object.stable_id = node.stable_id;
  object.parent = node.parent;
  object.children = node.children;
  object.local = node.local;
  return object;
}

// What a node shows: its mesh and skeleton, its camera, its light. (The skeleton's bones are
// found once every object is in the scene: see Scene::joints_of.)
void copy_parts(const NodeDesc& node, GameObject& object) {
  object.mesh = node.mesh;
  object.skin = node.skin;
  object.camera = node.camera;
  object.light = node.light;
}

float number_or(const PropertyMap& props, const char* key, float otherwise) {
  return static_cast<float>(get_number(props, key).value_or(otherwise));
}

ScreenLevel screen_level_of(const PropertyMap& props) {
  const ScreenLevel unset;
  return {number_or(props, props::kScreenSizeFrom, unset.from), number_or(props, props::kScreenSizeTo, unset.to),
          number_or(props, props::kLodRadius, unset.radius), number_or(props, props::kLodFade, unset.fade),
          get_bool(props, props::kLodMade).value_or(unset.made)};
}

// Where an object is drawn as an impostor, and how sharp: none unless its props say (one too near,
// or an atlas that is no power of two within the limits, is left as if not said; a grid finer than
// its atlas holds is made as fine as it holds).
ImpostorDesc impostor_of(const PropertyMap& props) {
  ImpostorDesc impostor;
  const auto from = get_number(props, props::kImpostorFrom);
  if (from && *from >= kNearestImpostor) impostor.from = static_cast<float>(*from);
  const auto atlas = get_number(props, props::kImpostorAtlas);
  if (atlas && impostor_atlas_allowed(static_cast<int>(*atlas))) impostor.atlas = static_cast<int>(*atlas);
  const auto views = get_number(props, props::kImpostorViews);
  const int asked = views ? static_cast<int>(*views) : kDefaultImpostorViews;
  impostor.views = fitted_impostor_views(asked, impostor.atlas);
  return impostor;
}

// Where an object is drawn, and how far away (its levels of detail and impostor).
void apply_distances(const PropertyMap& props, GameObject& object) {
  if (const auto from = get_number(props, props::kVisibleFrom)) object.visible_from = static_cast<float>(*from);
  if (const auto to = get_number(props, props::kVisibleTo)) object.visible_to = static_cast<float>(*to);
  object.screen_level = screen_level_of(props);
  object.impostor = impostor_of(props);
}

// What a node's custom properties say about the object itself (its skeleton is known by then).
void apply_props(const PropertyMap& props, GameObject& object) {
  object.props = props;
  object.tag = get_string(props, props::kTag).value_or("");
  object.visible = get_bool(props, props::kVisible).value_or(true);
  object.prefab = get_bool(props, props::kPrefab).value_or(false);
  object.collider_only = get_bool(props, props::kColliderOnly).value_or(false);
  object.cast_shadow = get_bool(props, props::kCastShadow).value_or(true);
  object.view_model = get_bool(props, props::kViewModel).value_or(false);
  object.sways = get_bool(props, props::kSway).value_or(object.skin == kNoIndex);
  if (const auto tint = get_string(props, props::kTint)) {
    object.tint = parse_hex_color(*tint).value_or(Vec3::one());
  }
  object.glow = std::clamp(number_or(props, props::kGlow, 1.0f), 0.0f, props::kBrightestGlow);
  apply_distances(props, object);
}

// The weights a node's shape keys start at: its own when it has one for each key, else its mesh's.
const std::vector<float>& starting_weights(const NodeDesc& node, const MeshDesc& mesh) {
  const bool own = !node.morph_weights.empty() && node.morph_weights.size() == mesh.target_weights.size();
  return own ? node.morph_weights : mesh.target_weights;
}

// The shape keys of its mesh, at the weights the node starts them at.
void give_shape_keys(const NodeDesc& node, const SceneDesc& desc, GameObject& object) {
  if (!is_index_of(object.mesh, desc.meshes.size())) return;
  const MeshDesc& mesh = desc.meshes[static_cast<std::size_t>(object.mesh)];
  object.morph_names = mesh.target_names;
  object.morph_weights = starting_weights(node, mesh);
  object.morph_rest = object.morph_weights;
}

GameObject object_of(const NodeDesc& node, ObjectId id, const SceneDesc& desc) {
  GameObject object = placed_object(node, id);
  copy_parts(node, object);
  give_shape_keys(node, desc, object);
  apply_props(node.props, object);
  return object;
}

}  // namespace

Scene Scene::from_desc(const SceneDesc& desc) {
  Scene scene;
  scene.objects_.reserve(desc.nodes.size());
  for (std::size_t i = 0; i < desc.nodes.size(); ++i) {
    GameObject object = object_of(desc.nodes[i], static_cast<ObjectId>(i), desc);
    object.serial = new_object_serial();
    // Parents come first, so a prefab's descendants inherit the flag.
    if (scene.is_prefab(object.parent)) object.prefab = true;
    scene.objects_.push_back(std::move(object));
  }
  scene.loaded_count_ = scene.objects_.size();
  for (std::size_t i = 0; i < desc.nodes.size(); ++i) scene.objects_[i].joints = scene.joints_of(desc.nodes[i], desc);
  return scene;
}

namespace {

ObjectId created_parent(const std::vector<ObjectId>& ids, int parent) {
  if (parent < 0) return kNoObject;
  const auto index = static_cast<std::size_t>(parent);
  if (index >= ids.size()) return kNoObject;
  return ids[index];
}

GameObject rigid_object(const NodeDesc& node, ObjectId id, ObjectId parent, int mesh_offset, const SceneDesc& assets) {
  GameObject object = placed_object(node, id);
  copy_parts(node, object);
  apply_props(node.props, object);
  object.serial = new_object_serial();
  object.stable_id.clear();
  if (object.mesh != kNoIndex) object.mesh += mesh_offset;
  give_shape_keys(node, assets, object);
  object.parent = parent;
  object.children.clear();
  object.prefab = false;
  return object;
}

}  // namespace

std::vector<ObjectId> Scene::instantiate_rigid(const std::vector<NodeDesc>& nodes, int mesh_offset,
                                               const SceneDesc& assets) {
  std::vector<ObjectId> ids;
  ids.reserve(nodes.size());
  for (const auto& node : nodes) {
    const ObjectId id = free_slot();
    const ObjectId parent = created_parent(ids, node.parent);
    objects_[id] = rigid_object(node, id, parent, mesh_offset, assets);
    if (parent != kNoObject) objects_[parent].children.push_back(id);
    ids.push_back(id);
  }
  return ids;
}

std::vector<ObjectHandle> Scene::joints_of(const NodeDesc& node, const SceneDesc& desc) const {
  std::vector<ObjectHandle> bones;
  if (!is_index_of(node.skin, desc.skins.size())) return bones;
  for (const int joint : desc.skins[static_cast<std::size_t>(node.skin)].joints) bones.push_back(handle(joint));
  return bones;
}

void Scene::refresh_from_desc(const SceneDesc& desc, ObjectId id) {
  const NodeDesc& node = desc.nodes.at(static_cast<std::size_t>(id));
  GameObject object = object_of(node, id, desc);
  object.serial = at(id).serial;
  object.joints = joints_of(node, desc);
  if (is_prefab(object.parent)) object.prefab = true;
  objects_[id] = std::move(object);
}

}  // namespace redgem
