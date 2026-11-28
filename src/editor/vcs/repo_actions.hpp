#pragma once

// What the editor's Changes panel and the MCP tools do with a game's folder, each as git commands
// on a GitRunner. Each waits for git: called off the editor's thread.

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/git_status.hpp"

namespace redgem::vcs {

// GitHub refuses a file larger than this (bytes) unless it goes through LFS.
inline constexpr std::uintmax_t kGitHubFileLimitBytes = 100ull * 1024 * 1024;
// How many versions the history lists unless told otherwise.
inline constexpr int kHistoryLength = 20;
// The remote the editor publishes to.
inline constexpr const char* kRemoteName = "origin";

// How an action went: `error` says why it did not, in words for the user.
struct ActionResult {
  ActionResult() = default;
  // A failure, for `return {why}`.
  ActionResult(std::string why) : error(std::move(why)) {}  // NOLINT(google-explicit-constructor)
  ActionResult(std::string why, std::string what_to_know) : error(std::move(why)), note(std::move(what_to_know)) {}

  std::string error;
  std::string note;  // what the user should know of an action that went (empty for most)
  bool ok() const { return error.empty(); }
};

// Whether the folder is a repository already (it has its own .git).
bool is_repository(const std::filesystem::path& folder);

// Makes `folder` a repository fit for a game: git init, the .gitignore and .gitattributes (only the
// lines they lack), LFS, and a first version of everything. On a repository already set up, it
// changes nothing.
ActionResult set_up(GitRunner& git, const std::filesystem::path& folder);

// The changed files, every untracked file listed alone.
RepoStatus read_status(GitRunner& git);
// The last `count` versions, newest first; only those that changed `file` when it is given.
std::vector<Version> read_history(GitRunner& git, int count, const std::string& file = "");
// Whether a remote to push to is set.
bool has_remote(GitRunner& git);

// The changed files of `status` larger than GitHub takes that do not go through LFS.
std::vector<std::string> too_large_files(GitRunner& git, const std::filesystem::path& folder, const RepoStatus& status);

// Saves every change as a version with `message`, then pushes it when there is a remote. Refused,
// with nothing saved, when the message is empty, nothing changed, a conflict is open or a file is
// too large (too_large_files). With nothing changed and versions not pushed yet, it pushes them.
ActionResult save_version(GitRunner& git, const std::filesystem::path& folder, const std::string& message);
// Whether nothing changed and versions wait to be pushed (a push GitHub refused, a merge Get changes
// made, a first push that failed): save_version then pushes them alone.
bool waits_to_push(GitRunner& git, const RepoStatus& status);
// Pulls the remote's versions in. A binary both sides changed is left as a conflict, unmerged.
ActionResult get_changes(GitRunner& git);
// Puts `file` back as it was in version `id` (a change to save like any other).
ActionResult restore_file(GitRunner& git, const std::string& id, const std::string& file);

// Which side a conflict keeps.
enum class Side { Mine, Theirs };
// Ends the conflict on `file` with its whole copy from one side (or without the file, when that
// side deleted it).
ActionResult keep_side(GitRunner& git, const std::string& file, Side side);

// Pushes the current branch to the remote, setting it as the upstream; LFS files go with it.
ActionResult push(GitRunner& git);

}  // namespace redgem::vcs
