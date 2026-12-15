#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "scene/impostor.hpp"
#include "scene/property.hpp"
#include "scene/scatter.hpp"
#include "scene/scene_desc.hpp"
#include "scene/transform.hpp"

namespace redgem {

using ObjectId = int;
inline constexpr ObjectId kNoObject = kNoIndex;
// Which object a slot holds: no two objects ever get the same serial, in any scene of the session,
// so a reference that kept one can tell when its object is gone even if the slot holds another.
using ObjectSerial = std::uint64_t;
inline constexpr ObjectSerial kNoSerial = 0;
// A serial no object had before.
ObjectSerial new_object_serial();

// How a part of the engine keeps an object it does not own, to find it again later (a bone, a
// wheel, a character's own clip, a behaviour's object): Scene::resolve finds that object only,
// and nothing once it is destroyed, even when its slot holds a new object by then.
// The rule: what keeps an object past the step it was handed it keeps a handle. Only a registry
// the engine itself updates in the step an object is destroyed may key by bare id (the physics
// bodies, and the scene's own hierarchy and copies).
struct ObjectHandle {
  ObjectId id = kNoObject;
  ObjectSerial serial = kNoSerial;

  bool operator==(const ObjectHandle& other) const { return id == other.id && serial == other.serial; }
  bool operator!=(const ObjectHandle& other) const { return !(*this == other); }
  bool operator<(const ObjectHandle& other) const { return serial < other.serial; }  // serials never repeat
};
inline constexpr ObjectHandle kNoHandle{};

// A level of detail's sizes on screen (props `screen_size_from`, `screen_size_to`, `lod_radius`,
// `lod_fade`, `lod_made`; see props.hpp): none while `radius` is 0.
struct ScreenLevel {
  float from = 0.0f;
  float to = std::numeric_limits<float>::infinity();
  float radius = 0.0f;
  float fade = 0.0f;
  bool made = false;  // made as the game loaded: its switches move with the quality's level detail
};

struct GameObject {
  ObjectId id = kNoObject;
  ObjectSerial serial = kNoSerial;
  std::string name;
  // Identity in the loaded scene file; live copies have none and must not alias their source.
  std::string stable_id;
  std::string tag;
  ObjectId parent = kNoObject;
  std::vector<ObjectId> children;
  Transform local;
  int mesh = kNoIndex;
  int skin = kNoIndex;  // skeleton deforming the mesh (index into the scene description's skins)
  // The objects acting as that skeleton's joints, in the skin's order. Copies made by clone()
  // point at their own copies of the bones.
  std::vector<ObjectHandle> joints;
  std::optional<CameraDesc> camera;
  // How far a shake (Camera.shake) has a camera off its place, in its own axes, while the game
  // runs: only what it shows moves, never the object, so a script moving it keeps its own pose.
  Transform camera_shake;
  std::optional<LightDesc> light;
  PropertyMap props;
  bool visible = true;
  Vec3 tint = Vec3::one();  // multiplies the colors of this object's mesh (prop `tint = "#rrggbb"`)
  // Multiplies the glow of this object's materials (prop `glow`): 0 dark, 1 as they are, 2 twice as
  // bright. One window of many sharing a material lit, the rest dark.
  float glow = 1.0f;
  // The shape keys (morph targets) of its mesh by name, and how much of each it shows: the mesh's
  // own weights at first, then what clips (weights channels) and scripts (GameObject#morph) set.
  std::vector<std::string> morph_names;
  std::vector<float> morph_weights;
  std::vector<float> morph_rest;  // the mesh's own weights: what a clip laid over by less than whole starts from
  // Drawn only while this far from the camera, in meters (props `visible_from`, `visible_to`).
  float visible_from = 0.0f;
  float visible_to = std::numeric_limits<float>::infinity();
  ScreenLevel screen_level;  // and only while this big on screen
  // Drawn as an impostor of its mesh past `impostor.from` meters (props `impostor_from`, `impostor_atlas`).
  ImpostorDesc impostor;
  bool prefab = false;         // a template for Scene.spawn: not simulated, not drawn
  bool collider_only = false;  // its mesh only sizes its collider (prop `collider_only`): not drawn
  bool cast_shadow = true;     // in the sun's shadows (prop `cast_shadow`)
  // Drawn as the view model, with what is under it (prop `view_model`; see props::kViewModel).
  bool view_model = false;
  // Whether wind sways its foliage (prop `sway`; unless said, it does when no skeleton moves it).
  bool sways = true;
  // For objects made by clone(): the object of the loaded scene this one copies (animations of
  // the original also move its copies) and the root of the copy it belongs to.
  ObjectId copy_of = kNoObject;
  ObjectId copy_root = kNoObject;
  // On the root of a copy: seconds its animations run ahead of the original's, so a crowd of
  // copies does not move in step.
  float animation_offset = 0.0f;
  bool destroyed = false;
  bool pending_destroy = false;
};

// Runtime object hierarchy. An id is a slot. The slots of the loaded scene's objects are theirs for
// good (id == node index); the slot of an object made while the game runs (a copy) is used again
// once that object is destroyed, so a game that keeps spawning does not keep growing. What tells
// two objects of one slot apart is their serial (see ObjectSerial).
// Implemented in parts: scene.cpp (finding, placing and destroying objects), scene_from_desc.cpp
// (the objects of a loaded file) and scene_copies.cpp (live copies).
class Scene {
 public:
  static Scene from_desc(const SceneDesc& desc);
  // Makes one object of a from_desc scene again from its node, as from_desc would, keeping its
  // serial: for an edit to the node itself (where it is, its light, its camera). The node's place
  // in the hierarchy and its being a prefab must not have changed; for that, make the scene again.
  void refresh_from_desc(const SceneDesc& desc, ObjectId id);

  std::size_t size() const { return objects_.size(); }
  bool is_alive(ObjectId id) const;
  // A handle to an alive object (kNoHandle for any other id), and the id of the object a handle
  // was made for while it is still alive (kNoObject once it is destroyed).
  ObjectHandle handle(ObjectId id) const;
  ObjectId resolve(ObjectHandle handle) const;
  GameObject& at(ObjectId id);
  const GameObject& at(ObjectId id) const;

  ObjectId find(const std::string& name) const;
  // Finds an original node by its file identity, independent of names and runtime slots.
  ObjectId find_by_stable_id(const std::string& identity) const;
  std::vector<ObjectId> find_all_by_tag(const std::string& tag) const;
  std::vector<ObjectId> alive_ids() const;
  // The camera the game is seen through: the one chosen (choose_main_camera) while it is alive and
  // still a camera, else the first alive object holding a camera, or kNoObject.
  ObjectId main_camera() const;
  // Chooses the camera the game is seen through; kNoObject goes back to the first one. The choice
  // is the scene's: a scene loaded anew starts with none.
  void choose_main_camera(ObjectId id);

  Transform world_transform(ObjectId id) const;
  void set_world_transform(ObjectId id, const Transform& world);
  void set_world_position(ObjectId id, Vec3 position);
  void set_world_rotation(ObjectId id, Quat rotation);

  // Whether putting `id` under `parent` would make it its own ancestor: `parent` is `id` or one of
  // the objects under it.
  bool would_cycle(ObjectId id, ObjectId parent) const;
  // Puts an object under another one (kNoObject: at the root of the scene), at the end of its
  // children. keep_world keeps where it is in the world; otherwise it keeps its local transform and
  // moves with the new parent. A part of a copy becomes the root of a copy of its own. The caller
  // refuses a parent that would_cycle.
  void set_parent(ObjectId id, ObjectId parent, bool keep_world);

  // Whether an object is shown: it and every object above it are visible (a hidden object hides
  // everything under it). Its own `visible` flag is what scripts read and set.
  bool shown(ObjectId id) const;
  // True for objects marked `prefab = true` and their descendants.
  bool is_prefab(ObjectId id) const { return valid(id) && objects_[id].prefab; }
  // Copies `source` and its descendants as live (non-prefab) objects at the root of the scene.
  // Returns the ids of the copies, the copy of `source` first; none for a source that is not
  // alive. Copies are new objects: one made of an object pending destruction lives on.
  std::vector<ObjectId> clone(ObjectId source);
  // The same, as (original, its copy) pairs in that order.
  std::vector<std::pair<ObjectId, ObjectId>> clone_pairs(ObjectId source);
  std::vector<ObjectId> instantiate_rigid(const std::vector<NodeDesc>& nodes, int mesh_offset, const SceneDesc& assets);
  // The alive copies of an object of the loaded scene (see GameObject::copy_of).
  std::vector<ObjectId> copies_of(ObjectId original) const;

  // Marks the object and all its descendants for destruction at the end of the step.
  void request_destroy(ObjectId id);
  // Objects marked for destruction but still alive (their on_destroy can still use them), every
  // parent ahead of its children.
  std::vector<ObjectId> pending_destroy_ids() const;
  // Completes the destruction of a pending object (after its on_destroy ran): it leaves its parent
  // and the copies of its original, and its slot may then hold a new object.
  void finalize_destroy(ObjectId id);

  // Copies of meshes in great numbers that are not objects (Scatter: see scatter.hpp).
  Scattered& scattered() { return scattered_; }
  const Scattered& scattered() const { return scattered_; }

 private:
  // Adds the copy of one object under `parent` (kNoObject for the root of a copy, whose root is
  // then itself). Returns its id.
  ObjectId add_copy(ObjectId original, ObjectId parent, ObjectId root);
  // Copies `source` and what is under it, parents first: (original, its copy) pairs, the copy of
  // `source` first.
  std::vector<std::pair<ObjectId, ObjectId>> copy_subtree(ObjectId source);
  // A copied character is deformed by its own copied bones (bones outside the copy stay shared).
  // Takes (original, its copy) pairs.
  void with_copied_joints(const std::vector<std::pair<ObjectId, ObjectId>>& copies);
  // What a copied bone handle becomes: the copy of a bone copied with it, the same bone when it
  // lies outside the copy, and unchanged (finding nothing) when the bone is gone.
  ObjectHandle copied_joint(ObjectHandle joint, const std::vector<std::pair<ObjectId, ObjectId>>& copies) const;
  bool valid(ObjectId id) const { return is_index_of(id, objects_.size()); }
  // The first alive object holding a camera, or kNoObject.
  ObjectId first_camera() const;
  // Whether an id is an alive camera of the game (not a template's).
  bool is_live_camera_id(ObjectId id) const;
  // Whether an object is inside a copy, not its root (see GameObject::copy_root).
  static bool is_part_of_copy(const GameObject& object);
  // A part taken out of a copy is the root of a copy of its own from then on, with what it carries:
  // the clip of the copy it left no longer poses it, and nothing of it names that copy's root,
  // whose slot may hold another object later. Changes `from` to `to` in `id`'s subtree.
  void move_copy_root(ObjectId id, ObjectId from, ObjectId to);
  // A slot for a new copy: one a destroyed copy left, else a new one at the end.
  ObjectId free_slot();
  // The handles of the bones of a node's skin, which must all be in the scene by then.
  std::vector<ObjectHandle> joints_of(const NodeDesc& node, const SceneDesc& desc) const;
  // Puts the pending objects of `id`'s subtree in `out`, parents first.
  void append_pending(ObjectId id, std::vector<ObjectId>& out) const;
  // Whether a pending object's parent is pending too (so the parent lists it).
  bool parent_is_pending(const GameObject& object) const;
  void leave_parent(const GameObject& object);
  void leave_copies(const GameObject& object);
  // Whether a destroyed object's slot may hold a new object: one made while the game ran.
  bool reusable(const GameObject& object) const;

  std::vector<GameObject> objects_;
  std::size_t loaded_count_ = 0;      // slots of the loaded scene's objects, never used again
  std::vector<ObjectId> free_slots_;  // left by destroyed copies, used again last in first out
  std::unordered_map<ObjectId, std::vector<ObjectId>> copies_;  // original -> its copies not finalized
  Scattered scattered_;
  ObjectHandle chosen_camera_;  // the camera a script chose to see through (Camera.main =)
};

}  // namespace redgem
