#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "app/engine.hpp"
#include "app/scenery_run.hpp"
#include "editor/document/scene_document.hpp"
#include "editor/inspector_logic.hpp"
#include "editor/new_object_kinds.hpp"
#include "editor/selection.hpp"
#include "editor/pose_preview.hpp"
#include "editor/prefab_instances.hpp"
#include "editor/prefab_preview.hpp"
#include "editor/scene_recovery.hpp"
#include "scene/shapes/terrain.hpp"
#include "input/input.hpp"
#include "physics/collision_layers.hpp"
#include "scene/scene.hpp"

namespace redgem {

enum class PlayState { Editing, Playing, Paused };

// What a game played from the editor is played with. Everything but the input may be missing:
// the game is then silent, or shown by nobody.
struct PlayDevices {
  InputSource& input;              // feeds the game (the editor gates it by viewport focus)
  AudioSystem* audio = nullptr;    // what the game sounds through
  Presenter* presenter = nullptr;  // who shows the game (the editor's Scene view)
};

// Everything the editor does, minus the UI: the document, selection, preview scene and play mode.
// Play runs a copy of the edited scene in an Engine; Stop throws that runtime away, so the document
// is exactly as it was before Play.
class EditorSession {
 public:
  // The game's scene.glb, the scene it starts with, open for editing.
  static std::variant<std::unique_ptr<EditorSession>, std::string> open(const std::filesystem::path& game_dir);

  SceneDocument& document() { return document_; }
  const std::filesystem::path& game_dir() const { return game_dir_; }
  const CollisionLayers& collision_layers() const { return collision_layers_; }
  void refresh_collision_layers();
  bool set_collision_layer(const std::vector<ObjectId>& objects, const std::string& name);
  // The scene being edited, by the name scripts load it with ("main" is scene.glb, see
  // editor/game_scenes.hpp).
  const std::string& scene_name() const { return scene_name_; }
  // Opens another scene of the game in place of this one, with its own undo history; its unsaved
  // edits are dropped, so ask first. False, and why in `error`, when it cannot be read, or while
  // the game runs.
  bool open_scene(const std::string& name, std::string& error);

  // The scene to draw: the live runtime while playing, otherwise the edited scene.
  const Scene& scene() const;
  const SceneDesc& scene_desc() const { return document_.desc(); }
  // Rendering sees inherited assets; document commands keep authored node indices and content.
  const SceneDesc& preview_desc() const;
  ObjectId authored_object(ObjectId id) const;
  Transform placement_world(ObjectId id) const;
  // The world transform an object's authored local is relative to: its parent's, and for a child
  // hung from an inherited prefab part (props::kPrefabParent), that part's too.
  Transform authored_parent_world(ObjectId id) const;
  void sync_preview_assets(const std::vector<int>& changed_meshes);
  std::uint64_t preview_generation() const { return prefab_preview_.generation(); }
  // After every document edit, one of these so the preview reflects it: refresh_preview makes it
  // all again (anything that adds, removes or moves nodes in the hierarchy, undo, redo, a changed
  // prop); refresh_node makes one node's object again, for an edit to that node only (its
  // placement, light or camera), which is what a drag repeats every frame.
  void refresh_preview();
  void refresh_node(ObjectId node);

  // Pose preview (editor_session_pose.cpp): while editing, an object shown as a clip of the scene
  // poses it some seconds in, in the Scene view only; the document, and every save, keep the rest
  // pose. It ends when another object is selected, at Play, or with end_pose_preview.
  // The clips that move `id` (see pose_preview::clips_moving).
  std::vector<int> clips_moving(ObjectId id) const;
  // Shows `id`, the object selected, posed by `clip` at `seconds`; false while playing, for an
  // object that is not the one selected, or for a clip that does not move it.
  bool preview_pose(ObjectId id, int clip, float seconds);
  // Back to the rest pose.
  void end_pose_preview();
  const std::optional<pose_preview::Pose>& pose_preview() const { return pose_; }

  // The first object selected (kNoObject without one): the one the Inspector shows alone, the
  // terrain the brush shapes.
  ObjectId selection() const { return selection_.primary(); }
  // Every selected object.
  const Selection& selected() const { return selection_; }
  // The selected objects none of whose ancestors is selected (see top_level_of): what the group
  // commands move, copy, duplicate and delete.
  std::vector<int> selected_roots() const;
  // Only `id` (nothing for kNoObject).
  void select(ObjectId id);
  void select_all(const std::vector<ObjectId>& ids);
  void add_to_selection(const std::vector<ObjectId>& ids);
  // A click on an object (see Selection::click); `order` is the rows the Hierarchy lists.
  void click_select(ObjectId id, ClickMode mode, const std::vector<ObjectId>& order = {});
  void select_by_name(const std::string& name);

  // Editing commands (ignored while playing), on every selected object at once, each one undo
  // step. They keep the selection meaningful: copies are selected, deleted objects are not.
  void duplicate_selection();
  void delete_selection();
  // The selected objects with everything under them, as the clipboard holds them (see
  // SceneDocument::copy_nodes). nullopt without a selection, or with why in `error`.
  std::optional<std::vector<std::uint8_t>> copy_selection(std::string& error);
  // The same, and then the objects are deleted.
  std::optional<std::vector<std::uint8_t>> cut_selection(std::string& error);
  // Adds objects copied from this scene or another one under `parent` (kNoObject = top level),
  // where they were in the world. They become the selection. False, with why in `error`, when
  // nothing could be pasted (or while playing).
  bool paste(const std::vector<std::uint8_t>& copied, ObjectId parent, std::string& error);
  // Where Paste puts objects: next to the selected object (under its parent), or at the top level.
  ObjectId paste_parent() const;
  // Places an object where it should be in the world, under its parent, as a drag does: not
  // recorded (call document().checkpoint() once when the drag begins).
  void place_in_world(ObjectId id, const Transform& world);
  // One number of the placement of each of the selection's top-level objects (see selected_roots),
  // as the Inspector of several objects edits it; not recorded, like place_in_world.
  void set_roots_axis(inspector_logic::TransformPart part, int axis, float value, float min_scale);

  // Creating objects at a world position (usually in front of the editor camera). The new object
  // becomes the selection. Return kNoObject while playing.
  ObjectId create_empty(Vec3 position);
  ObjectId create_primitive(PrimitiveShape shape, Vec3 position);
  ObjectId create_light(LightType type, Vec3 position);
  ObjectId create_camera(Vec3 position);
  // Flat ground to sculpt, centered under `position`.
  ObjectId create_terrain(Vec3 position);
  bool is_terrain(ObjectId id) const;
  // Where a ray in the world meets a terrain's ground (in the world).
  std::optional<Vec3> terrain_hit(ObjectId terrain, Vec3 origin, Vec3 direction) const;
  // One brush stroke on a terrain around a point of the world: `radius` in meters, `amount` in
  // meters (Raise, Lower) or as a 0..1 share (Smooth, Flatten). Call document().checkpoint() once
  // when a stroke begins. False when nothing changed or while playing.
  bool sculpt_terrain(ObjectId terrain, Vec3 world_point, float radius, float amount, SculptMode mode);
  bool paint_terrain(ObjectId terrain, Vec3 world_point, float radius, float amount, Color tint);
  // The ground layers of a terrain (see scene/ground/terrain_layers.hpp); null when it has none.
  const TerrainLayers* terrain_layers(ObjectId terrain) const;
  // One stroke of the Paint brush on a terrain with ground layers: `brush` (its radius in meters
  // of the world) paints its layer into the weights around a point of the world. Call
  // document().checkpoint() once when a stroke begins. False when nothing changed or while playing.
  bool paint_layer(ObjectId terrain, Vec3 world_point, LayerBrush brush);
  // An object whose properties set the scene's sky, fog and effects (see render/environment.hpp),
  // filled with a sunset to start from. Selects the existing one if the scene already has it.
  ObjectId create_environment();
  // Adds a .glb model (e.g. from models/) to the scene at a world position, optionally under
  // another object. One undo step. Its import settings (core/import_settings.hpp) are applied, and
  // a model of models/ is remembered on its object (props::kModelFile) for reimport_model.
  ObjectId import_model(const std::filesystem::path& path, Vec3 position, std::string& error,
                        ObjectId parent = kNoObject);
  // Imports `model_file` (inside models/) again under every object of the scene that holds it,
  // with its import settings as they are now: what those objects held is replaced, and their own
  // name, placement, properties and scripts stay. One undo step for each object. The count done;
  // `error` says why the next one could not be.
  int reimport_model(const std::string& model_file, std::string& error);
  // Places a game-relative prefab GLB as an empty linked reference, one undo step.
  // Invalid dependencies or placements leave the document and selection unchanged.
  ObjectId place_prefab(const std::string& file, Vec3 position, std::string& error, ObjectId parent = kNoObject);
  bool can_export_prefab() const { return editing() && selected_roots().size() == 1; }
  // Saves the selected hierarchy as a reusable file, leaving this scene unchanged.
  bool export_prefab(const std::string& name, std::string& error);
  // A prefab placement's overrides (editor_session_overrides.cpp; see prefab_instances.hpp), each
  // change one undo step, refused while the game runs or on an object that is no placement.
  bool is_placement(ObjectId id) const;
  // What the placement overrides, a field per row; empty (with why in `error`) when its overrides
  // cannot be read.
  std::vector<prefab_instances::Field> prefab_fields(ObjectId placement, std::string& error) const;
  // Drops one field of a part, every override of a part (`name` empty), or all of them (both empty).
  bool revert_prefab_field(ObjectId placement, const std::string& path, const std::string& name, std::string& error);
  // Writes the overrides into the prefab file (saved at once: every placement of it gets them).
  bool apply_prefab(ObjectId placement, std::string& error);
  // Replaces the placement with plain objects, which become the selection; kNoObject on failure.
  ObjectId unpack_prefab(ObjectId placement, std::string& error);
  // Moves `child` under `parent` (kNoObject = top level), keeping where it is in the world.
  void reparent(ObjectId child, ObjectId parent);
  // The same for the selection's top level (see selected_roots), one undo step. What would go
  // under itself stays where it is.
  void reparent_selection(ObjectId parent);
  // Adds a script file (scripts/<file>) to the object's script list.
  void attach_script(ObjectId id, const std::string& file);
  // Gives the object a joint of that kind to the world (Add Component > Joint), or takes its joint
  // away, one undo step each (editor_session_joints.cpp).
  void add_joint(ObjectId id, JointKind kind);
  // Changes the kind of its joint: what the old kind alone took goes (a hinge's limits in degrees
  // are not a slider's in meters), its other end, anchor, axis and break force stay.
  void set_joint_kind(ObjectId id, JointKind kind);
  void remove_joint(ObjectId id);
  // Holds the object's joint to `other` (kNoObject: the world).
  void set_joint_partner(ObjectId id, ObjectId other);
  void undo();
  void redo();
  // Writes the scene being edited back to its file.
  bool save(std::string& error);
  const std::string& recovery_problem() const { return recovery_.problem(); }
  bool recovery_pending() const { return recovery_.pending(); }
  bool recovery_source_changed() const { return recovery_.source_changed(); }
  bool recover_scene(std::string& error);
  void ignore_recovery() { recovery_.ignore(); }
  bool discard_recovery(std::string& error) { return recovery_.discard(error); }
  bool discard_unsaved_recovery(std::string& error) { return recovery_.discard_unsaved(error); }
  void autosave(float seconds);

  // Writes it as a new scene of the game (scenes/<name>.glb), which is then the one edited.
  // Refused when the scene uses files next to it (images, buffers) and would move to another
  // folder, where it would not find them.
  bool save_as(const std::string& name, std::string& error);

  PlayState play_state() const { return play_state_; }
  // No game runs: the scene can be edited.
  bool editing() const { return play_state_ == PlayState::Editing; }
  // Starts the game on the scene as it is edited now. What `devices` names has to outlive the play.
  bool play(const PlayDevices& devices, std::string& error);
  void pause(bool paused);
  void stop();
  // Advances the running game; does nothing while editing or paused.
  void tick(float frame_seconds);
  // Exactly one fixed frame of a paused game, without resuming ordinary ticking.
  bool step();
  Engine* runtime() { return runtime_.get(); }

  // Reloads the edited scene's file when it changed on disk (e.g. re-exported from Blender) and there are no
  // unsaved edits. With unsaved edits the change stays pending for the user to decide.
  // Returns true when it reloaded.
  bool reload_if_changed_on_disk();
  // Lays the scene script's scenery on the preview (app/scenery_run.hpp): the copies Scatter.place
  // lays in the game, drawn before Play. As the scene opens, is read again or saved as another, and
  // (lay_scenery_if_stale, which says whether it did) when the game's scripts changed or an edit
  // renumbered the meshes or objects the copies name, while the scene is edited.
  void lay_scenery();
  bool lay_scenery_if_stale();
  // Lays it now when an edit left it to be laid: before a picture is drawn, so none is without it.
  void lay_scenery_left();
  bool external_change_pending() const { return external_change_pending_; }
  // Throws away the edits and loads the file from disk.
  bool reload_from_disk();
  // Keeps the edits; the next save overwrites the outside change.
  void keep_my_edits() { external_change_pending_ = false; }

 private:
  // Whether a placement's overrides can be changed now; why not in `error`.
  bool can_change_placement(ObjectId placement, std::string& error) const;
  // Whether `pose` can be shown: the game is stopped, its object is the one selected, and its
  // clip moves it.
  bool can_pose(const pose_preview::Pose& pose) const;
  // What finds the pose's object and clip again after an edit renumbers them: their id and name.
  struct PoseMarks {
    std::string object_id;
    std::string clip_name;
    bool operator==(const PoseMarks& other) const {
      return object_id == other.object_id && clip_name == other.clip_name;
    }
  };
  PoseMarks marks_of(const pose_preview::Pose& pose) const;
  // Whether the pose's indices still name its object and its clip.
  bool pose_still_there(const pose_preview::Pose& pose) const;
  // Lays the previewed pose, if any, on the preview scene (after it is made again).
  void show_pose();
  // Ends the pose preview once its object is no longer the one selected.
  void keep_pose_with_selection();
  // A child moved to another parent no longer hangs from a prefab part (unrecorded).
  void unhang(int index);
  EditorSession(std::filesystem::path game_dir, SceneDocument document);
  // The document just read from its file is edited from now on: nothing selected, and the file
  // followed for changes others make to it.
  void begin_editing();
  void apply_layer_settings();
  std::pair<std::size_t, std::size_t> preview_numbering() const;
  // The copies of the preview before it was made again, kept when they still name what it holds.
  void keep_scenery(Scattered scenery);
  // Reads the ground layers the objects name and the document does not hold yet (a layers file
  // that cannot be read is warned of once, and its object keeps its own material).
  void follow_terrain_layers();
  void hold_layers_named(const std::string& name);
  // Writes the weights painted since the last save into the game's terrains/ folder.
  bool save_weights(std::string& error);
  // Whatever is saved last is what the file on disk holds.
  void note_saved();
  void follow_scene_file(bool offer_archives = false);
  void forget_recovery();
  void use_disk_document(SceneDocument document);
  // Whether the scene can be saved as `file` and still find the files it uses (see save_as).
  bool files_found_from(const std::filesystem::path& file, std::string& error) const;
  // Whether an object can be edited now: the game is stopped, and there is one.
  bool can_edit(ObjectId id) const { return editing() && document_.has_node(id); }
  bool can_sculpt(ObjectId terrain) const { return editing() && is_terrain(terrain); }
  // A game runs and is not paused.
  bool playing() const { return play_state_ == PlayState::Playing && runtime_ != nullptr; }
  // The file on disk is another than the one loaded, and no game runs that reads the loaded one.
  bool reload_wanted(std::filesystem::file_time_type write_time) const {
    return write_time != loaded_write_time_ && editing() && !recovery_.pending();
  }
  // The selection after an edit that renumbers the objects: the ones called `names`.
  void refresh_and_reselect(const std::vector<std::string>& names);
  ObjectId place_linked(const std::string& file, const Transform& world, ObjectId parent, std::string& error);
  ObjectId place_new(int node, Vec3 position);
  // import_model's document part: the model added under `parent`, its settings applied.
  int add_model(const std::filesystem::path& path, std::string& error, int parent);
  void tag_model(int node, const std::filesystem::path& path);
  // The stable ids of the objects that hold `model_file`.
  std::vector<std::string> model_copies(const std::string& model_file) const;
  // Each of those still there, until one fails; the count done.
  int reimport_copies(const std::vector<std::string>& ids, const std::filesystem::path& path, std::string& error);
  bool reimport_copy(const std::string& root_id, const std::filesystem::path& path, std::string& error);
  // Moves what `fresh_id` holds under `root_id`, then drops what `root_id` held and `fresh_id`.
  std::string swap_model_nodes(const std::string& root_id, const std::string& fresh_id);
  // What every creation does: `add` makes the object (one undo step) and it is placed and
  // selected, while the game is stopped (kNoObject while it runs).
  ObjectId place_created(const std::function<int()>& add, Vec3 position);
  ObjectId create_kind(new_objects::Kind kind, Vec3 position);
  // Names of the selected objects: how the selection is found again after an edit that renumbers
  // the objects.
  std::vector<std::string> selected_names() const;
  std::vector<std::string> names_of(const std::vector<ObjectId>& ids) const;
  void select_by_names(const std::vector<std::string>& names);
  // The ones of `ids` that are objects of the scene.
  std::vector<ObjectId> known(const std::vector<ObjectId>& ids) const;
  // Whether the selection can be edited now: the game is stopped, and something is selected.
  bool can_edit_selection() const { return editing() && !selection_.empty(); }

  bool can_place_under(ObjectId parent) const { return editing() && valid_parent(parent); }
  bool valid_parent(ObjectId parent) const { return parent == kNoObject || document_.has_node(parent); }
  std::vector<Transform> placement_worlds(const std::vector<int>& objects) const;
  std::vector<Transform> locals_under(const std::vector<int>& objects, const Transform& parent) const;
  void move_roots(const std::vector<std::string>& names, const std::string& parent,
                  const std::vector<Transform>& locals);
  void place_pasted(const std::vector<int>& objects, const std::string& parent, const Transform& parent_world);
  std::filesystem::path game_dir_;
  std::set<std::string> unreadable_layers_;  // layers files that could not be read, warned of once
  prefabs::Limits prefab_limits_;            // game.json's budgets, read as the game opens
  CollisionLayers collision_layers_;
  std::optional<std::pair<std::filesystem::file_time_type, std::uintmax_t>> layer_settings_stamp_;
  SceneDocument document_;
  std::string scene_name_;        // of the document's file, kept as it opens or is saved as another
  Scene preview_;                 // its scattered copies are the scenery's (lay_scenery), kept as it is made again
  ScriptsStamp scenery_scripts_;  // the scripts the scenery was laid with
  // How many meshes and objects the preview had when the scenery was laid: its copies name them
  // by number, so an edit that changes either leaves the scenery to be laid again.
  std::pair<std::size_t, std::size_t> scenery_numbering_{};
  bool scenery_stale_ = false;
  PrefabPreview prefab_preview_;
  std::optional<pose_preview::Pose> pose_;
  PoseMarks pose_marks_;
  Scene posed_;  // the preview with the pose laid on it: what the Scene view shows while posing
  Selection selection_;
  PlayState play_state_ = PlayState::Editing;
  std::unique_ptr<Engine> runtime_;
  AudioSystem* game_audio_ = nullptr;  // what the running game sounds through, when it has something
  std::filesystem::file_time_type loaded_write_time_{};
  bool external_change_pending_ = false;
  SceneRecovery recovery_;
};

}  // namespace redgem
