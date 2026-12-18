#pragma once

// What an expansion read from its prefab files, kept by the editor's preview between one expansion
// and the next: an edit that only adds, removes or moves objects then reads no file again, and
// leaves every mesh, material and image at the number it had.

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

#include "scene/prefab_import.hpp"

namespace redgem::prefabs {

// How a file stood when it was read.
struct FileStamp {
  std::uintmax_t bytes = 0;
  std::filesystem::file_time_type written;
  bool operator==(const FileStamp& other) const { return bytes == other.bytes && written == other.written; }
};
FileStamp stamp_of(const std::filesystem::path& file);

struct KeptFile {
  Source source;  // its assets are in the scene they were transferred to, at source.assets
  FileStamp stamp;
};

struct Kept {
  std::map<std::string, KeptFile> files;  // by their path in the game
  SceneDesc assets;                       // the images, materials and meshes of them all, between two expansions
  bool empty() const { return files.empty(); }
};

// Whether every file kept is still as it was read.
bool still_as_read(const Kept& kept, const std::filesystem::path& game_dir);
// Moves the assets of the kept files out of an expanded scene, whose own come first (`own` of each).
void take_assets(Kept& kept, SceneDesc& expanded, const Assets& own);
// Moves them behind the assets of a scene about to be expanded, that has as many of its own.
void lay_assets(Kept& kept, SceneDesc& scene);

}  // namespace redgem::prefabs
