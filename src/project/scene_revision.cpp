#include "project/scene_revision.hpp"

#include <algorithm>
#include <optional>
#include <cctype>
#include <string_view>
#include <system_error>
#include <vector>

#include "app/encoder_process.hpp"
#include "core/config.hpp"
#include "core/files.hpp"
#include "core/string_helpers.hpp"
#include "core/translations.hpp"
#include "project/closest_words.hpp"
#include "project/scene_diff.hpp"
#include "project/tool_play.hpp"

namespace redgem::tools {
namespace {

namespace fs = std::filesystem;

constexpr const char* kGit = "git";
constexpr const char* kFolderFlag = "-C";  // git runs as if started in that folder
constexpr const char* kRevParse = "rev-parse";
constexpr const char* kInsideWorkTree = "--is-inside-work-tree";
constexpr const char* kShow = "show";
constexpr const char* kVerify = "--verify";
// The shortest object name Git gives in full (SHA-1's; SHA-256's are longer), and its letters.
constexpr std::size_t kShortestObjectName = 40;
constexpr std::string_view kObjectNameLetters = "0123456789abcdef";
constexpr char kLineEnd = '\n';
// "<revision>:./scene.glb": the file of that revision, by its path from the folder git runs in.
constexpr const char* kRevisionFileSeparator = ":";
constexpr const char* kFromHere = "./";
// The letters a revision is written with beside ASCII letters and digits: main, v1.2, HEAD~2,
// HEAD^, main@{1}, feature/door, 3fa2c1b.
constexpr std::string_view kRevisionPunctuation = "._/~^@{}-";
constexpr char kOptionMark = '-';
constexpr std::string_view kRange = "..";
// What a run of git says, the blob it names, and the scene a revision holds, in the scratch folder.
constexpr const char* kAnswerFile = "git.txt";
constexpr const char* kBlobFile = "blob.txt";
constexpr const char* kSceneAtRevision = "revision.glb";
constexpr const char* kShowErrors = "show.txt";  // what git says while it writes that scene
constexpr const char* kInWorkTree = "true";      // what git answers kInsideWorkTree in one
constexpr const char* kTrailingSpace = " \t\r\n";
constexpr const char* kCurrentFolder = ".";

bool revision_letter(char letter) {
  const auto code = static_cast<unsigned char>(letter);
  return std::isalnum(code) != 0 || kRevisionPunctuation.find(letter) != std::string_view::npos;
}

bool sized_revision(const std::string& revision) { return !revision.empty() && revision.size() <= kMostRevisionBytes; }

bool only_revision_letters(const std::string& revision) {
  return std::all_of(revision.begin(), revision.end(), revision_letter);
}

bool reads_as_option(const std::string& revision) { return revision.front() == kOptionMark; }

bool names_range(const std::string& revision) { return revision.find(kRange) != std::string::npos; }

bool ended_well(const ProcessEnd& end) { return end.started && end.exited && end.code == kExitSuccess; }

// Runs git in `folder` with `words`, what it prints (output and errors) written to `output`.
ProcessEnd git(const fs::path& folder, std::vector<std::string> words, const fs::path& output) {
  words.insert(words.begin(), {kGit, kFolderFlag, folder.string()});
  return run_to_end(words, output);
}

// The same with what git prints as errors written to `errors`, apart from its output.
ProcessEnd git_apart(const fs::path& folder, std::vector<std::string> words, const fs::path& output,
                     const fs::path& errors) {
  words.insert(words.begin(), {kGit, kFolderFlag, folder.string()});
  return run_to_end(words, output, errors);
}

// What git said in `output`, without the line end it closes with.
std::string git_said(const fs::path& output) {
  std::string error;
  std::string said = read_text_file(output, error).value_or("");
  said.erase(said.find_last_not_of(kTrailingSpace) + 1);
  return said;
}

// The last line of what git said: after any warning, what it was asked for.
std::string last_line(const std::string& said) { return said.substr(said.find_last_of(kLineEnd) + 1); }

// Whether `folder` is in a repository's work tree (not merely in its .git folder, or a bare one).
bool inside_repository(const fs::path& folder, const ScratchFolder& scratch) {
  const fs::path answer = scratch.path() / kAnswerFile;
  if (!ended_well(git(folder, {kRevParse, kInsideWorkTree}, answer))) return false;
  return last_line(git_said(answer)) == kInWorkTree;
}

// The folder git is run in: the scene file's.
fs::path folder_of(const fs::path& scene_file) {
  return scene_file.has_parent_path() ? scene_file.parent_path() : fs::path(kCurrentFolder);
}

ToolResult no_revision(const std::string& revision, const fs::path& scene_file, const fs::path& said) {
  return failed(tr("project.scene.no_revision",
                   {{"revision", revision}, {"file", scene_file.filename().string()}, {"problem", git_said(said)}}));
}

std::string revision_file(const std::string& revision, const fs::path& scene_file) {
  return revision + kRevisionFileSeparator + kFromHere + scene_file.filename().generic_string();
}

bool object_name(const std::string& name) {
  const bool sized = name.size() >= kShortestObjectName;
  return sized && name.find_first_not_of(kObjectNameLetters) == std::string::npos;
}

// The blob of `scene_file` at `revision`; nothing, with what git said in `said`, when there is none.
std::optional<std::string> blob_at(const fs::path& folder, const std::string& revision, const fs::path& scene_file,
                                   const fs::path& said) {
  if (!ended_well(git(folder, {kRevParse, kVerify, revision_file(revision, scene_file)}, said))) return std::nullopt;
  const std::string blob = last_line(git_said(said));
  return object_name(blob) ? std::optional<std::string>(blob) : std::nullopt;
}

ToolResult compare_saved_revision(const SceneDesc& current, const std::string& name, const fs::path& scene_file,
                                  const std::string& revision, const ScratchFolder& scratch, std::size_t limit) {
  const fs::path folder = folder_of(scene_file);
  const fs::path blob_answer = scratch.path() / kBlobFile;
  const auto blob = blob_at(folder, revision, scene_file, blob_answer);
  if (!blob) return no_revision(revision, scene_file, blob_answer);
  // Keep warnings apart from the binary scene.
  const fs::path before = scratch.path() / kSceneAtRevision;
  const fs::path errors = scratch.path() / kShowErrors;
  if (!ended_well(git_apart(folder, {kShow, *blob}, before, errors))) return no_revision(revision, scene_file, errors);
  // A scene kept in Git LFS is a pointer file in Git, and `git show` reads that pointer, not
  // the scene: say so, rather than read the pointer as a scene and fail as one.
  if (is_git_lfs_pointer(before))
    return failed(
        tr("project.scene.lfs_pointer_revision", {{"file", scene_file.filename().string()}, {"revision", revision}}));
  return compare_scene_file(current, name, before, limit);
}

}  // namespace

bool names_scene_file(const std::string& against) {
  return lowered(fs::path(against).extension().string()) == config::kSceneExtension;
}

bool names_earlier_save(const std::string& against) {
  std::error_code error;
  return names_scene_file(against) || fs::is_regular_file(fs::path(against), error);
}

bool valid_revision(const std::string& revision) {
  if (!sized_revision(revision)) return false;
  if (!only_revision_letters(revision)) return false;
  if (reads_as_option(revision)) return false;
  if (names_range(revision)) return false;
  return !names_scene_file(revision);
}

ToolResult compare_scene_revision(const SceneDesc& current, const std::string& name, const fs::path& scene_file,
                                  const std::string& revision, std::size_t limit) {
  if (!valid_revision(revision)) return failed(tr("project.scene.bad_revision", {{"revision", revision}}), kExitUsage);
  if (!scene_file.has_filename()) return failed(tr("project.scene.never_saved"));
  const ScratchFolder scratch;  // (gone, with what git wrote in it, when this ends)
  const fs::path folder = folder_of(scene_file);
  if (!inside_repository(folder, scratch)) return failed(tr("project.scene.not_in_git", {{"folder", folder.string()}}));
  return compare_saved_revision(current, name, scene_file, revision, scratch, limit);
}

}  // namespace redgem::tools
