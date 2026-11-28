#pragma once

// The two files that make a game's folder a repository fit for a game: .gitignore (what the
// engine and the editor leave behind, never part of a game) and .gitattributes (which files go
// through Git LFS, and that git never merges them).

#include <filesystem>
#include <string>
#include <vector>

namespace redgem::vcs {

inline constexpr const char* kIgnoreFile = ".gitignore";
inline constexpr const char* kAttributesFile = ".gitattributes";

// The extensions (without the dot) of the large files the engine loads: models, pictures, sounds,
// fonts and videos. Each goes through LFS.
const std::vector<std::string>& lfs_extensions();
// Whether `file`'s extension (in any case) is one of lfs_extensions().
bool is_lfs_file(const std::filesystem::path& file);

// The lines of a game's .gitignore: build output, the editor's recovery copies and their locks,
// files half written, caches and recordings. Lockfiles such as Gemfile.lock are kept.
std::vector<std::string> ignore_lines();
// The lines of a game's .gitattributes: each LFS extension through LFS, as a binary that a merge
// leaves whole (a conflict on one is kept mine or theirs, never merged).
std::vector<std::string> attribute_lines();

// `existing` (a file's text, maybe empty) with each of `wanted` that it lacks added at its end,
// after a heading comment. The same text when it lacks none: setting up twice changes nothing.
std::string with_missing_lines(const std::string& existing, const std::vector<std::string>& wanted);

}  // namespace redgem::vcs
