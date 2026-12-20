#pragma once

#include <cstddef>
#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "editor/document/glb_file.hpp"
#include "editor/document/glb_usage.hpp"
#include "scene/ground/ground_brush.hpp"
#include "scene/shapes/primitives.hpp"
#include "scene/scene_desc.hpp"
#include "scene/shapes/terrain.hpp"

namespace redgem {

namespace model_import {
struct JsonOffsets;
struct DescOffsets;
}  // namespace model_import

// The scene being edited: the loaded glTF plus editor changes, with undo/redo and saving back
// into the same .glb. Existing meshes and textures are kept as they are; created primitives and
// imported models append theirs.
class SceneDocument {
 public:
  static std::variant<SceneDocument, std::string> open(const std::filesystem::path& path);
  static std::variant<SceneDocument, std::string> open_recovery(const std::filesystem::path& source, GlbFile file,
                                                                const std::vector<std::uint8_t>& bytes);
  // A document with no objects yet, saved to `path` on save() (new games start from it).
  static SceneDocument create_empty(const std::filesystem::path& path);

  const SceneDesc& desc() const { return desc_; }
  const NodeDesc& node(int index) const { return desc_.nodes.at(index); }
  int node_count() const { return static_cast<int>(desc_.nodes.size()); }
  // Whether `index` is one of the nodes.
  bool has_node(int index) const { return index >= 0 && index < node_count(); }
  const std::filesystem::path& path() const { return path_; }
  // The files next to it the scene's images and buffers name (their "uri"s), which a copy saved
  // in another folder would no longer find; empty when it carries everything in itself.
  std::vector<std::string> linked_files() const;
  // True when the nodes or materials differ from what is on disk (undoing back to the saved
  // state clears it).
  long long version() const { return version_; }
  // A bounded authored copy for recovery; retains path, dirty state and undo/redo.
  std::optional<GlbFile> recovery_copy(std::string& error);
  // A validated recovery copy becomes unsaved work for the original file.
  void recovered_as(const std::filesystem::path& source);
  bool dirty() const { return version_ != saved_version_; }

  // Records an undo step. Edits below call it themselves unless `record` is false, so a gizmo
  // drag can call checkpoint() once and then stream unrecorded transform updates.
  void checkpoint();
  // Groups node edits, empty-node creation and subtree deletion into one undo step.
  // The callback returns an error to roll back, preserving prior undo/redo. It must not save,
  // import/create assets, duplicate asset-backed nodes, or edit materials/terrain. Exceptions also roll back.
  bool edit_nodes(const std::function<std::string()>& edit, std::string& error);
  // Makes objects that bring assets with them (`make`: a shape, a light, a camera, a terrain, a
  // copy; it records its own undo step), then runs `edit` as part of that same step. When `edit`
  // fails (an error, or an exception) the step is undone as Undo would, leaving no redo step.
  bool make_then_edit(const std::function<void()>& make, const std::function<std::string()>& edit, std::string& error);
  void set_name(int index, const std::string& name);
  void set_local(int index, const Transform& local, bool record = true);
  void set_prop(int index, const std::string& key, const PropertyValue& value, bool record = true);
  // Light / camera settings of a node that has one (ignored otherwise).
  void set_light(int index, const LightDesc& light, bool record = true);
  void set_camera(int index, const CameraDesc& camera, bool record = true);
  void remove_prop(int index, const std::string& key, bool record = true);
  // Copies the node and its children next to it. Returns the index of the copy. A skinned
  // character copied together with its bones gets its own skeleton, and the clips that move the
  // original move the copy too.
  int duplicate(int index);
  // The same for several nodes at once, one undo step for all. Returns the copies, in the order
  // of `roots` (none of which may be under another one: see top_level_of in editor/selection.hpp).
  std::vector<int> duplicate(const std::vector<int>& roots);
  // Removes the node and its children. Indices of later nodes shift down.
  void remove(int index);
  // The same for several nodes at once, one undo step for all.
  void remove(const std::vector<int>& roots);

  // The nodes `roots` with everything under them, as a .glb of their own: what is copied to the
  // clipboard. It holds their meshes, materials, skeletons and animations, and their pictures
  // (the ones that are files next to the scene carried inside, so it can be pasted anywhere).
  // The roots (none under another one) are its top-level nodes, placed where they are in the
  // world. nullopt, with why in `error`, when it cannot be made.
  // The editor can supply resolved world placements for roots under prefab references.
  // (Not const: reshaped terrains are written into the scene's binary chunk first, as saving does.)
  std::optional<std::vector<std::uint8_t>> copy_nodes(const std::vector<int>& roots, std::string& error,
                                                      const std::vector<Transform>& worlds = {});
  // Adds the nodes of such a .glb (from this scene or another one) under `parent` (kNoIndex = top
  // level), where they were in the world, with names no other node has. One undo step. Returns
  // the pasted top-level nodes; none, with why in `error`, when the bytes are not a scene.
  std::vector<int> paste_nodes(const std::vector<std::uint8_t>& glb, int parent, std::string& error);

  // Creating objects. Each returns the new node index and records one undo step.
  int add_empty(const std::string& name, int parent = kNoIndex);
  // A built-in shape with its own material of `color`, plus a fitting static collider.
  int add_primitive(PrimitiveShape shape, const std::string& name, Color color, int parent = kNoIndex);
  int add_light(LightType type, const std::string& name, Color color, float intensity, int parent = kNoIndex);
  int add_camera(const std::string& name, float fov_y_radians, int parent = kNoIndex);
  // A terrain: flat ground of `color` that can be sculpted, with a collider that follows its shape.
  int add_terrain(const std::string& name, const TerrainGrid& grid, Color color, int parent = kNoIndex);
  // The grid of a terrain node; nullopt when the node is not a terrain made here.
  std::optional<TerrainGrid> terrain_grid(int node) const;
  // One brush stroke on a terrain, in the terrain's own space. Like a gizmo drag, it is not
  // recorded by itself: call checkpoint() once when a stroke begins. False when nothing changed.
  bool sculpt_terrain(int node, const TerrainBrush& brush);
  bool paint_terrain(int node, const TerrainBrush& brush, Color tint);
  // Meshes reshaped since the last call (the renderer has to upload their vertices again).
  std::vector<int> take_changed_meshes();

  // Ground layers (see scene/ground/terrain_layers.hpp), held in desc().terrains: the session
  // reads them from the game's folder, the document keeps their weights in its undo steps.
  // The layers files the objects name (props::kTerrainLayers) whose layers are not held yet.
  std::vector<std::string> missing_terrain_layers() const;
  // Holds the layers read from a terrain's files. Not an edit: nothing to undo.
  void hold_terrain_layers(TerrainLayers layers);
  // Points every held terrain at the first object with a mesh that names it now (at none when no
  // object does, so undoing a delete finds its weights as they were). Call after nodes change.
  void relink_terrain_layers();
  // The layers of a terrain object; null when it has none.
  const TerrainLayers* terrain_layers(int node) const;
  // One brush stroke that paints a layer into a terrain's weights, in the mesh's own space. Like
  // sculpt_terrain, it is not recorded by itself. False when nothing changed.
  bool paint_layer(int node, const LayerBrush& brush);
  // The terrains whose weights changed since the last save and an object shows: the session writes
  // their pictures, then calls weights_saved. (Weights no object shows any more are not written:
  // the files keep them as other scenes may use them, unless undo brings their object back.)
  std::vector<const TerrainLayers*> unsaved_weights() const;
  void weights_saved();
  // Moves a node (and its children) under `new_parent` (kNoIndex = scene root), keeping its world
  // placement. Returns the node's new index (nodes keep parents before children). Refuses cycles
  // and invalid indices (returns `index` unchanged).
  // An inherited parent offset can require a local placement computed by the preview.
  int reparent(int index, int new_parent, bool record = true, const Transform* local_override = nullptr);
  // Adds every object of another .glb (meshes, materials, textures) under a new empty named after
  // the file, itself under `parent`. Returns that node, or kNoIndex with `error` set. Skeletons
  // and animations (shape keys and their weights too) come along. Models using several buffers
  // are refused; the model's lights/cameras are dropped.
  int import_model(const std::filesystem::path& path, std::string& error, int parent = kNoIndex);
  // A level of detail of a mesh node: a child named `name` that draws `indices` (one list for each
  // part of the node's mesh) of the same vertices, with `props`. The new mesh shares the file's
  // vertex data. Unrecorded: it joins the step before (the model's import). Returns the child;
  // kNoIndex when the node has no mesh or the lists do not fit its parts.
  int add_detail_level(int node, const std::vector<std::vector<std::uint32_t>>& indices, const std::string& name,
                       const PropertyMap& props);

  // Materials (shared by every object whose mesh uses them).
  int material_count() const { return static_cast<int>(desc_.materials.size()); }
  const MaterialDesc& material(int index) const { return desc_.materials.at(index); }
  // Material of the first part of the node's mesh, or kNoIndex.
  int material_of(int node) const;
  // How many nodes show this material.
  int material_users(int material) const;
  void set_material(int index, const MaterialDesc& material, bool record = true);
  // Adds a picture file (PNG, JPEG, WebP or KTX2, e.g. from the game's images/ folder) to the
  // scene: its bytes go inside the scene's file, as an image a material's texture slot can
  // show. The same picture added again is the image it already is. Returns the image's
  // number, or kNoIndex with why in `error`. (Images are only ever added; saving leaves out
  // the ones no material shows.)
  int add_image(const std::filesystem::path& file, std::string& error);
  // What an image is called in the file (the picture file it came from), "" when nothing.
  std::string image_name(int image) const;

  // Drops the last checkpoint if nothing changed since (a click on a gizmo or field without moving it).
  void drop_checkpoint_if_unchanged();

  bool can_undo() const { return !undo_.empty(); }
  bool can_redo() const { return !redo_.empty(); }
  bool undo();
  bool redo();

  // How much undo keeps: at most this many steps, and at most this many bytes of what only the
  // undo and redo steps still use (their copies of the objects, terrains and layer weights; the vertices,
  // pictures and file bytes of deleted objects and undone imports), checked as each step begins.
  // The oldest steps go first; the latest one always stays.
  // What no step can bring back any more is let go of.
  static constexpr std::size_t kMaxUndoSteps = 200;
  static constexpr std::size_t kMaxHistoryBytes = std::size_t{256} * 1024 * 1024;  // 256 MiB
  // What only the undo and redo steps keep in memory now, in bytes: an estimate (see
  // scene_document_history_bytes.cpp).
  std::size_t history_bytes();

  bool save(std::string& error);
  bool save_as(const std::filesystem::path& path, std::string& error);
  // What the last successful save wrote of the scene's data (its binary chunk: vertices, pictures,
  // animation keys), and what it left out of what the document holds: data repeated elsewhere in
  // the scene, and data no object uses any more. Both in bytes; zero before the first save.
  struct SaveReport {
    std::size_t written_bytes = 0;
    std::size_t left_out_bytes = 0;
  };
  const SaveReport& last_save() const { return last_save_; }

  // A name not used by any node: "Crate" -> "Crate.001" (Blender style).
  std::string unique_name(const std::string& base) const;

 private:
  class NodeEdit;
  // The vertices of a mesh that can be reshaped (a terrain).
  struct MeshShape {
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<std::uint8_t> colors;
    bool operator==(const MeshShape& other) const {
      return positions == other.positions && normals == other.normals && colors == other.colors;
    }
  };
  // A terrain's weights as an undo step keeps them: shared by the steps they did not change in.
  using KeptWeights = std::shared_ptr<const std::vector<std::uint8_t>>;
  struct WeightsCopy {
    std::uint64_t version = 0;  // of the weights it was taken from
    KeptWeights weights;
  };
  struct Snapshot {
    std::vector<NodeDesc> nodes;
    std::vector<MaterialDesc> materials;
    long long version = 0;
    std::map<int, MeshShape> shapes;             // of every terrain, by mesh index
    std::map<std::string, KeptWeights> weights;  // of every terrain with layers, by its name
    std::size_t bytes = 0;                       // what all of that takes (see bytes_of), worked out as it is kept
  };

  SceneDocument() = default;
  void keep_file(GlbFile glb);
  void touch();
  Snapshot snapshot() const;
  // Keeps the history within kMaxUndoSteps and kMaxHistoryBytes, then lets go of what no step
  // can bring back.
  void trim_history();
  // Whether the history is past its limits, with `kept` bytes of what only its steps use (see kept_bytes).
  bool history_too_long(std::size_t kept) const;
  static std::size_t bytes_of(const Snapshot& step);
  // The vertices, pictures and file bytes that only undo and redo steps use.
  std::size_t kept_bytes();
  // Every step goes on and off the undo and redo lists through these, which keep count of the
  // steps' bytes and of the meshes they show as they come and go (so nothing walks every step).
  void push_step(std::vector<Snapshot>& steps, Snapshot step);
  Snapshot pop_step(std::vector<Snapshot>& steps);
  void clear_redo();
  // Undoes the last step and forgets it (no redo): a step a failed edit made.
  void take_back_last_step();
  // Drops the oldest undo step; true when a mesh no other step shows, or a picture, may have left
  // the history with it.
  bool drop_oldest_step();
  // Takes a step out of the counts; true when a mesh no other step shows left the history with it.
  bool uncount_step(const Snapshot& step);
  bool uncount_mesh(int mesh);
  // Which meshes the nodes use now, and in some undo or redo step.
  std::vector<bool> meshes_in_use() const;
  std::vector<bool> meshes_in_history() const;
  // What the meshes `meshes` hold, and what those `kept` reach and those `used` do not in the
  // file: their bytes there, and the pictures.
  std::size_t vertex_bytes(const std::vector<bool>& meshes) const;
  std::size_t file_bytes(const std::vector<bool>& kept, const std::vector<bool>& used);
  std::size_t picture_bytes(const glb_usage::Usage& kept, const glb_usage::Usage& used) const;
  // The meshes nothing uses, now or in any step, that are still held.
  std::vector<int> meshes_out_of_reach() const;
  // Frees the vertices of meshes nothing can use any more, their bytes in the binary chunk and
  // the pictures only they showed. (They keep their numbers: nothing else is numbered anew.)
  void release_unreachable();
  void release_mesh(int mesh);
  void release_images(const std::vector<bool>& used);
  // The images some material shows, now or in an undo or redo step: they stay, whatever the
  // file's JSON (written on save) says.
  std::vector<bool> images_in_materials() const;
  // The pictures only undo and redo steps' materials show, in bytes: what undo keeps of them.
  std::size_t undo_picture_bytes() const;
  // An image the scene holds with these bytes already, or kNoIndex.
  int image_with(const std::vector<std::uint8_t>& bytes) const;
  // Keeps an image added for a slot (see unshown_images_); returns it.
  int hold_unshown(int image);
  // Whether two snapshots hold the same document, whatever their versions.
  static bool same_content(const Snapshot& a, const Snapshot& b);
  // Goes back to a snapshot (its nodes are moved out of it).
  void restore(Snapshot& state);
  // Puts the terrains back as a snapshot had them.
  void restore_shapes(const std::map<int, MeshShape>& shapes);
  // The weights of every terrain with layers, copied only when they changed since the last copy.
  std::map<std::string, KeptWeights> kept_weights() const;
  void restore_weights(const std::map<std::string, KeptWeights>& weights);
  TerrainLayers* held_layers(const std::string& name);
  // The weights only undo and redo steps hold, in bytes (each copy once).
  std::size_t undo_weights_bytes() const;
  // A mesh whose vertices changed: new bounds, and the renderer and the next save get to know.
  void mark_reshaped(int mesh);
  // Gives a reshaped mesh positions and normals of its own where it shares them with other data
  // (two copies of a model merged by a save, a file exported that way), so that writing its shape
  // over them changes it alone.
  void own_vertices(int mesh);
  // Writes a reshaped mesh's vertices over its old ones in the binary chunk (same count, so the
  // file does not grow).
  bool store_mesh_vertices(int mesh, std::string& error);
  // A terrain's positions and normals, over the ones those two accessors point at.
  bool store_shape(std::size_t positions, std::size_t normals, const PrimitiveDesc& ground);
  // Writes floats over the ones an accessor points at. False when they are not stored the way
  // the editor writes them (packed, and as many).
  bool store_stream(std::size_t accessor_index, const std::vector<float>& values);
  // The scene as it is now without its history, its vertices and its pictures (its binary chunk
  // stays empty): what copy_nodes cuts down and writes the JSON of.
  SceneDocument outline() const;
  // How much of everything a paste may add to there was before it: what an unfinished one is cut
  // back to.
  struct PasteMark {
    std::size_t bin, source_animations, meshes, materials, images, skins, animations, skin_joints, channels;
  };
  PasteMark paste_mark() const;
  // Undoes a paste whose undo step was recorded but that stopped half way.
  void take_back_paste(const PasteMark& mark, const model_import::JsonOffsets& offsets);
  // Keeps only the nodes `roots` and everything under them, the roots at the top level where they
  // are in the world.
  void keep_only(const std::vector<int>& roots, const std::vector<Transform>& worlds);
  // The glTF JSON and binary chunk brought up to date with the edits, as they are written.
  bool sync_for_writing(std::string& error);
  std::optional<std::vector<std::uint8_t>> clipboard_glb(const std::vector<int>& roots, std::string& error,
                                                         const std::vector<Transform>& worlds);
  std::vector<int> paste_file(const std::filesystem::path& path, int parent, std::string& error);
  std::vector<int> add_pasted(const SceneDesc& clip, const GlbFile& source, const std::filesystem::path& path,
                              int parent);
  // The pasted nodes: a model's description added without an object of its own around it, its
  // lights and cameras kept, its top-level nodes under `parent` where they were in the world.
  std::vector<int> append_pasted(const SceneDesc& clip, const model_import::JsonOffsets& json_offsets, int parent);
  void keep_lights_and_cameras(const SceneDesc& clip, int first);
  // The pasted top-level nodes (from `first` on), each placed under `parent` where it was in the world.
  std::vector<int> place_pasted_roots(int first, int parent);
  // Adds a model's entries to the file (see import_model); returns where they start.
  model_import::JsonOffsets merge_file(const GlbFile& source, const std::filesystem::path& path);
  // open, import_model and save_as themselves. Those three catch what these throw when a file
  // holds something else than glTF says it should, and report it like any other error.
  static std::variant<SceneDocument, std::string> open_file(const std::filesystem::path& path);
  int import_model_file(const std::filesystem::path& path, std::string& error, int parent);
  bool save_file(const std::filesystem::path& path, std::string& error);
  // Remembers what a save wrote (see last_save) and logs a line when it left out something the
  // previous save did not.
  void report_save(const std::filesystem::path& path, std::size_t written_bytes);
  // Takes out of the file what an import that failed half way had already added to it.
  void forget_model(const model_import::JsonOffsets& offsets, std::size_t bin_size, std::size_t animations);
  bool sync_glb(std::string& error);
  void sync_buffer();
  // Writes every node's light and camera into the glTF arrays (copies get their own entry).
  // `claimed`: the entries other nodes already use.
  void sync_lights_and_cameras();
  void sync_light(NodeDesc& node, const LightDesc& light, std::set<int>& claimed);
  void sync_camera(NodeDesc& node, const CameraDesc& camera, std::set<int>& claimed);
  // Writes the nodes in editor order; returns the numbers of the top-level ones.
  nlohmann::json sync_nodes();
  void sync_materials();
  // source_node number -> current node index (kNoIndex for deleted nodes).
  std::vector<int> current_node_indices() const;
  // Remembers which source nodes the description's skins and animations (from `first_skin` /
  // `first_animation` on) point at, given they currently hold description indices.
  void remember_node_references(std::size_t first_skin, std::size_t first_animation);
  void remember_joints(const SkinDesc& skin);
  void remember_channels(const AnimationDesc& animation);
  // The source node of a node (kNoIndex for kNoIndex).
  int source_of(int node) const;
  // Points the description's skins and animations at the nodes' current indices. Call after
  // anything that reorders, removes or restores nodes.
  void refresh_node_references();
  // Writes skins and animations into the glTF JSON with current node numbers.
  void sync_skins_and_animations(nlohmann::json& json) const;
  void sync_skins(nlohmann::json& json, const std::vector<int>& current) const;
  void sync_animations(nlohmann::json& json, const std::vector<int>& current) const;
  // Points every node at its skin's number in the file (`written`: skin index -> that number, or
  // kNoIndex for a skin left out).
  void sync_node_skins(nlohmann::json& json, const std::vector<int>& written) const;
  // The copies made by duplicate() (`count` nodes from `first_copy` on) become nodes of their own
  // in the file, with skeletons of their own. `copy_of`: node index -> its copy, or kNoIndex.
  // Adds a copy of each node of `source` (a subtree, its root first), wired to each other like
  // the originals and with the root's copy next to the root.
  void append_copies(const std::vector<int>& source, const std::vector<int>& copy_of);
  void give_copies_own_source_nodes(int first_copy, std::size_t count);
  void give_copies_own_skins(int first_copy, std::size_t count, const std::vector<int>& copy_of);
  // Index of a copy of a skin that moves the copied bones; nullopt when some of its bones were
  // not copied.
  std::optional<int> copy_skin(int original, const std::vector<int>& copy_of);
  // Points a copied skin and its glTF JSON at the copies of its bones. Returns their source nodes.
  std::vector<int> point_at_copies(SkinDesc& skin, nlohmann::json& json, const std::vector<int>& copy_of) const;
  // Every clip that moves a copied node moves its copy the same way (a channel of its own per
  // copied channel), so a duplicated character plays the clips of the original instead of
  // standing in the pose it was copied in. `source`: the copied nodes, `copy_of` as above but
  // without the copied roots (a copy's root stays where it is put).
  void give_copies_own_channels(const std::vector<int>& source, const std::vector<int>& copy_of);
  // The described channels of clip `animation` copied onto the copied nodes.
  void copy_described_channels(std::size_t animation, const std::vector<int>& copy_of);
  // False for invalid indices, a move into the node's own subtree and a move to where it already is.
  bool can_reparent(int index, int new_parent) const;
  // The top level, or one of the nodes.
  bool can_be_parent(int index) const { return index == kNoIndex || has_node(index); }
  // The three steps of import_model: where the model's entries will start, its glTF JSON, and its
  // scene description under a new object called `name`.
  model_import::JsonOffsets import_offsets() const;
  int append_model(const SceneDesc& scene, const GlbFile& source, const std::filesystem::path& path, int parent);
  // The model's nodes, skeletons and animations, kept apart like the scene's own (saving numbers
  // them again).
  void append_model_sources(const nlohmann::json& model, const model_import::JsonOffsets& offsets);
  void append_model_assets(const SceneDesc& model, const model_import::DescOffsets& offsets);
  int append_model_description(const SceneDesc& model, const model_import::JsonOffsets& json_offsets,
                               const std::string& name, int parent);
  void append_model_nodes(const SceneDesc& model, const model_import::DescOffsets& offsets);
  void append_model_animation(const SceneDesc& model, const model_import::DescOffsets& offsets);
  int append_node(NodeDesc node);
  void remember_ids();
  std::string fresh_id();
  void restore_materials(const std::vector<MaterialDesc>& snapshot);
  int append_material(const MaterialDesc& material);
  // A material with just a color and a roughness (what new shapes and terrains get).
  int append_plain_material(const std::string& name, Color color, float roughness);
  // A mesh of one part, in the description and in the file.
  int append_mesh(const std::string& name, const PrimitiveDesc& primitive);
  // What a file that holds something else than glTF says it should is reported as.
  static std::string unusable(const std::filesystem::path& path, const std::exception& problem);

  std::filesystem::path path_;
  GlbFile glb_;
  // glTF JSON of every node as loaded or imported, indexed by NodeDesc::source_node. Saving
  // rewrites glb_.json["nodes"] in editor order, so this copy is what keeps those indices valid.
  nlohmann::json source_nodes_ = nlohmann::json::array();
  // Skeletons and animations as loaded or imported (glTF JSON, node references in source_node
  // numbering). Saving writes them back with the nodes' current numbers.
  nlohmann::json source_skins_ = nlohmann::json::array();
  nlohmann::json source_animations_ = nlohmann::json::array();
  // The same references for the scene description: per skin its joints, per animation its
  // channels' nodes, as source_node numbers. desc_ holds them as current node indices.
  std::vector<std::vector<int>> skin_joint_sources_;
  std::vector<std::vector<int>> channel_node_sources_;
  SceneDesc desc_;
  std::set<std::string> issued_ids_;  // identities are never reused by this editing session
  std::vector<Snapshot> undo_;
  std::vector<Snapshot> redo_;
  std::size_t steps_bytes_ = 0;       // what the undo and redo steps hold, together
  std::map<int, int> steps_showing_;  // by mesh: how many undo and redo steps show it (none: not listed)
  // Every distinct state of the nodes gets a version; the saved one is remembered.
  long long version_ = 0;
  long long next_version_ = 0;
  long long saved_version_ = 0;
  bool changed_since_checkpoint_ = false;
  bool node_edit_active_ = false;
  std::set<int> changed_meshes_;           // reshaped since the renderer last asked
  std::set<int> unsaved_meshes_;           // reshaped since the last save
  std::set<int> released_meshes_;          // let go of: nothing can use them again
  std::set<std::string> unsaved_weights_;  // terrains painted since the last save, by name
  // The last copy of each terrain's weights an undo step took, by name: the next step shares it
  // while they stay the same.
  mutable std::map<std::string, WeightsCopy> weights_copies_;
  SaveReport last_save_;
  std::set<int> unshown_images_;  // added for a texture slot, no material shows them yet: held until one does
};

}  // namespace redgem
