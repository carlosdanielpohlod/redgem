#pragma once

// What git says about a game's folder, read from its machine-readable output: the changed files
// (`git status --porcelain=v2 -z --branch`) and the saved versions (`git log -z` in kLogFormat).

#include <cstdint>
#include <string>
#include <vector>

namespace redgem::vcs {

// How a file differs from the last saved version.
enum class FileChange { Added, Modified, Deleted, Renamed, Untracked, Conflicted };

// A short word for a change ("changed", "new", "conflict"), and the letter the panel shows it by.
const char* change_word(FileChange change);
const char* change_letter(FileChange change);

struct ChangedFile {
  std::string path;      // relative to the game's folder, with forward slashes
  std::string old_path;  // a renamed file's name before (empty otherwise)
  FileChange change = FileChange::Modified;
};

struct RepoStatus {
  std::string branch;    // empty on a detached head
  std::string upstream;  // empty without one ("origin/main")
  int ahead = 0;         // versions saved here and not pushed
  int behind = 0;        // versions on the remote and not pulled
  std::vector<ChangedFile> files;

  bool has_conflicts() const;
  bool clean() const { return files.empty(); }
};

// The status of `git status --porcelain=v2 -z --branch`. Lines it does not know are skipped.
RepoStatus parse_status(const std::string& output);

// One saved version.
struct Version {
  std::string id;  // the commit's full hash
  std::string author;
  std::int64_t time = 0;  // seconds since 1970
  std::string message;    // its first line
};

// The --format of `git log -z` that parse_history reads: hash, author, time, subject, split by
// the unit separator.
inline constexpr const char* kLogFormat = "--format=%H%x1f%an%x1f%at%x1f%s";

// The versions of `git log -z <kLogFormat>`, newest first. Records that do not fit are skipped.
std::vector<Version> parse_history(const std::string& output);

}  // namespace redgem::vcs
