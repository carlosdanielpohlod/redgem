#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include "scene/prefab_kept.hpp"
#include "scene/prefabs.hpp"

namespace redgem {
// The document stays authored; this disposable snapshot supplies inherited rendering data.
class PrefabPreview {
 public:
  // Publish a validated snapshot while keeping renderer generations monotonic.
  void adopt(PrefabPreview&& ready);
  const std::string& error() const { return error_; }
  // Expands the document anew. The prefab files already read are kept while they, and how many assets
  // the document has of its own, stay as they were: the generation then stays too, as every asset
  // keeps its number (those of a file new to the scene come last).
  void rebuild(const SceneDesc& document, const std::filesystem::path& game_dir, const prefabs::Limits& limits = {});
  const SceneDesc* resolved() const { return resolved_.get(); }
  // Where a placement's inherited parts are (an authored index -> its origin), empty without one.
  const prefabs::Origins& origins() const { return origins_; }
  // The placement-relative transform of the inherited part an authored child hangs from, or null.
  const Transform* attachment(int node) const;
  bool refresh(const SceneDesc& document, int node);
  bool sync_assets(const SceneDesc& document, const std::vector<int>& changed_meshes);
  std::uint64_t generation() const { return generation_; }

 private:
  static constexpr std::size_t kAssetKinds = 3;  // meshes, materials and images determine import offsets
  using Counts = std::array<std::size_t, kAssetKinds>;
  static Counts counts(const SceneDesc& scene);
  void load(const SceneDesc& document, const std::filesystem::path& game_dir, const prefabs::Limits& limits);
  // Readies what was read for the next expansion (false: it must all be read again).
  bool keep_files(const SceneDesc& document, const std::filesystem::path& game_dir);
  // Whether it expanded (why not is thrown away: reading it all again says it, or mends it).
  bool expand_kept(const SceneDesc& document, const std::filesystem::path& game_dir, const prefabs::Limits& limits);
  void forget_snapshot();
  void report(const std::string& error);
  // The terrains' weights painted since (false when the terrains are not the snapshot's any more).
  bool sync_weights(const SceneDesc& document);
  void remember_references(const SceneDesc& document);
  bool reference_unchanged(const NodeDesc& node, int id) const;
  bool refresh_root_node(const NodeDesc& authored, int node, const prefabs::Origin& origin);
  bool refresh_plain_node(const NodeDesc& authored, int node);
  // Whether a node's overrides and prefab_parent are what the snapshot was resolved with.
  bool links_unchanged(const NodeDesc& node, int id) const;
  std::unique_ptr<SceneDesc> resolved_;
  prefabs::Origins origins_;
  prefabs::Kept kept_;
  std::map<int, PropertyValue> references_;
  std::map<int, std::string> links_;  // overrides and prefab_parent, of the nodes that have them
  Counts base_counts_{};
  std::uint64_t generation_ = 0;
  std::string error_;
};
}  // namespace redgem
