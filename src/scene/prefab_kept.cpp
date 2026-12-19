#include "scene/prefab_kept.hpp"

#include <algorithm>
#include <iterator>
#include <system_error>
#include <vector>

namespace redgem::prefabs {
namespace {

// Moves what `from` has past its first `first` to the end of `to`.
template <typename T>
void move_tail(std::vector<T>& from, std::size_t first, std::vector<T>& to) {
  const auto tail = from.begin() + static_cast<std::ptrdiff_t>(std::min(first, from.size()));
  to.insert(to.end(), std::make_move_iterator(tail), std::make_move_iterator(from.end()));
  from.erase(tail, from.end());
}

void move_assets(SceneDesc& from, const Assets& own, SceneDesc& to) {
  move_tail(from.images, static_cast<std::size_t>(own.images), to.images);
  move_tail(from.materials, static_cast<std::size_t>(own.materials), to.materials);
  move_tail(from.meshes, static_cast<std::size_t>(own.meshes), to.meshes);
}

}  // namespace

FileStamp stamp_of(const std::filesystem::path& file) {
  std::error_code problem;
  FileStamp stamp;
  stamp.bytes = std::filesystem::file_size(file, problem);
  stamp.written = std::filesystem::last_write_time(file, problem);
  return stamp;
}

bool still_as_read(const Kept& kept, const std::filesystem::path& game_dir) {
  return std::all_of(kept.files.begin(), kept.files.end(), [&game_dir](const auto& entry) {
    return stamp_of(game_dir / std::filesystem::u8path(entry.first)) == entry.second.stamp;
  });
}

void take_assets(Kept& kept, SceneDesc& expanded, const Assets& own) {
  kept.assets = SceneDesc{};
  move_assets(expanded, own, kept.assets);
}

void lay_assets(Kept& kept, SceneDesc& scene) { move_assets(kept.assets, Assets{}, scene); }

}  // namespace redgem::prefabs
