#pragma once

// Where else a program may be on Linux and the Mac, for an editor started from a desktop launcher
// or an AppImage: such an editor lacks the PATH a terminal sets up, so a Node.js installed by nvm,
// asdf, Volta or fnm (and the npx beside it) is not on its PATH. find_program then also looks in
// the login shell's PATH and in the folders those tools install into.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace redgem::agent {

#ifdef _WIN32
inline constexpr char kSearchPathSeparator = ';';
#else
inline constexpr char kSearchPathSeparator = ':';
#endif

// The names of a folder's subfolders: the file system's, or a test's own.
using FolderLister = std::function<std::vector<std::string>(const std::filesystem::path& folder)>;

// Node.js version folders as nvm names them, newest first ("v20.11.0", "v18.19.1", "v9.0.0").
std::vector<std::string> newest_first(std::vector<std::string> versions);

// The folders to look in after PATH, joined by kSearchPathSeparator: those of `login_path` (the
// login shell's PATH), then nvm's versions under `home` (newest first), asdf's shims, Volta's and
// fnm's default, npm's own global folder, and Homebrew's and the system's local ones.
std::string extra_search_path(const std::string& login_path, const std::filesystem::path& home,
                              const FolderLister& subfolders);

// What a login shell printed after `marker` (the PATH it was asked for): whatever its start-up files
// printed before is left out. Empty when the marker is not there.
std::string text_after_marker(const std::string& output, const std::string& marker);

// Whether `folder` is one of the folders of `search_path`.
bool on_search_path(const std::filesystem::path& folder, const std::string& search_path);

// `folder` put before the folders of `search_path`.
std::string search_path_with(const std::filesystem::path& folder, const std::string& search_path);

}  // namespace redgem::agent
