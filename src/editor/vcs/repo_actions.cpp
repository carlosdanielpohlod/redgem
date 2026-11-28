#include "editor/vcs/repo_actions.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include "core/platform.hpp"
#include "core/translations.hpp"
#include "editor/vcs/repo_files.hpp"

namespace redgem::vcs {
namespace {

namespace fs = std::filesystem;

constexpr const char* kGitFolder = ".git";
constexpr const char* kMainBranch = "refs/heads/main";
constexpr const char* kLfsFilter = "filter: lfs";
constexpr const char* kUserVariable = "USER";
constexpr const char* kWindowsUserVariable = "USERNAME";
constexpr const char* kFallbackName = "Game maker";
constexpr const char* kLocalEmailHost = "@localhost";
constexpr const char* kSpaces = " \t\r\n";
constexpr const char* kRejected = "[rejected]";
constexpr const char* kNoUsername = "could not read Username";
constexpr const char* kAuthFailed = "Authentication failed";
constexpr const char* kMineStage = " 2\t";  // in `git ls-files --unmerged`: "<mode> <hash> <stage>\t<file>"
constexpr const char* kTheirsStage = " 3\t";

std::string trimmed(const std::string& text) {
  const std::size_t start = text.find_first_not_of(kSpaces);
  if (start == std::string::npos) return "";
  return text.substr(start, text.find_last_not_of(kSpaces) - start + 1);
}

// What a failed command says, in git's words (its error, else its output).
ActionResult failure_of(const GitResult& result) {
  const std::string said = trimmed(result.errors.empty() ? result.output : result.errors);
  return {said.empty() ? std::string(tr("editor.vcs.git_failed")) : said};
}

ActionResult result_of(const GitResult& result) { return result.ok() ? ActionResult{} : failure_of(result); }

std::string read_file(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Adds to `file` the lines of `wanted` it lacks; false when it cannot be written.
bool complete_file(const fs::path& file, const std::vector<std::string>& wanted) {
  const std::string before = read_file(file);
  const std::string after = with_missing_lines(before, wanted);
  if (after == before) return true;
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << after;
  return static_cast<bool>(out);
}

ActionResult write_repo_files(const fs::path& folder) {
  const bool written =
      complete_file(folder / kIgnoreFile, ignore_lines()) && complete_file(folder / kAttributesFile, attribute_lines());
  return written ? ActionResult{} : ActionResult{tr("editor.vcs.files_unwritable")};
}

ActionResult start_repository(GitRunner& git, const fs::path& folder) {
  if (is_repository(folder)) return {};
  const GitResult made = git.run({"init"});
  if (!made.ok()) return failure_of(made);
  return result_of(git.run({"symbolic-ref", "HEAD", kMainBranch}));
}

std::string user_name() {
  std::string name = platform::environment(kUserVariable);
  if (name.empty()) name = platform::environment(kWindowsUserVariable);
  return name.empty() ? kFallbackName : name;
}

// A version needs an author: the one git is set up with, else the computer's user, in this
// repository alone (publishing names the GitHub account instead).
// Sets `key` in this repository when git finds it nowhere.
ActionResult set_if_missing(GitRunner& git, const char* key, const std::string& value) {
  if (git.run({"config", key}).ok()) return {};
  return result_of(git.run({"config", key, value}));
}

ActionResult ensure_identity(GitRunner& git) {
  const std::string name = user_name();
  ActionResult named = set_if_missing(git, "user.name", name);
  if (!named.ok()) return named;
  return set_if_missing(git, "user.email", name + kLocalEmailHost);
}

bool has_versions(GitRunner& git) { return git.run({"rev-parse", "--verify", "--quiet", "HEAD"}).ok(); }

// Every change, as one version. (A first version may have no files; a merge's may change none.)
ActionResult save_everything(GitRunner& git, const std::string& message) {
  const GitResult added = git.run({"add", "--all"});
  if (!added.ok()) return failure_of(added);
  return result_of(git.run({"commit", "--quiet", "--allow-empty", "-m", message}));
}

bool merging(GitRunner& git) { return git.run({"rev-parse", "--verify", "--quiet", "MERGE_HEAD"}).ok(); }

// Whether there is something to push: versions the upstream lacks, or no upstream yet (a first
// push that failed).
bool has_unpushed(GitRunner& git, const RepoStatus& status) {
  if (!status.upstream.empty()) return status.ahead > 0;
  return has_remote(git) && has_versions(git);
}

// Nothing changed, and versions wait to be pushed (one GitHub refused, or a merge of Get changes).
bool only_unpushed(GitRunner& git, const RepoStatus& status) {
  return status.clean() && !merging(git) && has_unpushed(git, status);
}

// Why nothing can be saved now; empty when it can.
std::string save_problem(GitRunner& git, const fs::path& folder, const RepoStatus& status) {
  if (status.has_conflicts()) return tr("editor.vcs.unresolved");
  if (status.clean() && !merging(git)) return tr("editor.vcs.nothing_to_save");
  const std::vector<std::string> large = too_large_files(git, folder, status);
  return large.empty() ? "" : tr("editor.vcs.too_large", {{"file", large.front()}});
}

// The remote has versions this one lacks: git says the push was "rejected".
bool refused_as_behind(const GitResult& result) { return result.errors.find(kRejected) != std::string::npos; }

// GitHub took no sign-in: git had none to give it (it may not ask, with no terminal), or a wrong one.
bool refused_sign_in(const GitResult& result) {
  const auto says = [&result](const char* words) { return result.errors.find(words) != std::string::npos; };
  return says(kNoUsername) || says(kAuthFailed);
}

bool lfs_works(GitRunner& git) { return git.run({"lfs", "version"}).ok(); }

ActionResult first_version(GitRunner& git) {
  const GitResult hooked = git.run({"lfs", "install", "--local"});
  if (!hooked.ok()) return failure_of(hooked);
  ActionResult identity = ensure_identity(git);
  if (!identity.ok() || has_versions(git)) return identity;
  return save_everything(git, tr("editor.vcs.first_version"));
}

// Whether `side` of a conflict still has `file` (the other side may have deleted it): git lists
// each side's copy as a stage of the file, 2 for mine and 3 for theirs.
bool side_has_copy(GitRunner& git, const std::string& file, Side side) {
  const std::string stage = side == Side::Mine ? kMineStage : kTheirsStage;
  return git.run({"ls-files", "--unmerged", "--", file}).output.find(stage) != std::string::npos;
}

bool is_kept(const ChangedFile& file) { return file.change != FileChange::Deleted; }

bool larger_than_github_takes(const fs::path& file) {
  std::error_code error;
  const std::uintmax_t bytes = fs::file_size(file, error);
  return !error && bytes > kGitHubFileLimitBytes;
}

bool goes_through_lfs(GitRunner& git, const std::string& file) {
  const GitResult result = git.run({"check-attr", "filter", "--", file});
  return result.output.find(kLfsFilter) != std::string::npos;
}

}  // namespace

bool is_repository(const fs::path& folder) {
  std::error_code error;
  return fs::exists(folder / kGitFolder, error);
}

ActionResult set_up(GitRunner& git, const fs::path& folder) {
  if (!lfs_works(git)) return {tr("editor.vcs.lfs_missing")};
  ActionResult started = start_repository(git, folder);
  if (!started.ok()) return started;
  const ActionResult files = write_repo_files(folder);
  return files.ok() ? first_version(git) : files;
}

RepoStatus read_status(GitRunner& git) {
  return parse_status(git.run({"status", "--porcelain=v2", "-z", "--branch", "--untracked-files=all"}).output);
}

std::vector<Version> read_history(GitRunner& git, int count, const std::string& file) {
  std::vector<std::string> arguments{"log", "-z", kLogFormat, "-n", std::to_string(count)};
  if (!file.empty()) arguments.insert(arguments.end(), {"--", file});
  return parse_history(git.run(arguments).output);
}

bool has_remote(GitRunner& git) { return !trimmed(git.run({"remote"}).output).empty(); }

std::vector<std::string> too_large_files(GitRunner& git, const fs::path& folder, const RepoStatus& status) {
  std::vector<std::string> large;
  for (const ChangedFile& file : status.files) {
    if (!is_kept(file) || !larger_than_github_takes(folder / fs::u8path(file.path))) continue;
    if (!goes_through_lfs(git, file.path)) large.push_back(file.path);
  }
  return large;
}

ActionResult save_version(GitRunner& git, const fs::path& folder, const std::string& message) {
  const RepoStatus status = read_status(git);
  if (only_unpushed(git, status)) return push(git);  // (a version saved before GitHub took it)
  if (trimmed(message).empty()) return {tr("editor.vcs.no_message")};
  const std::string problem = save_problem(git, folder, status);
  if (!problem.empty()) return {problem};
  ActionResult identity = ensure_identity(git);
  if (!identity.ok()) return identity;
  ActionResult saved = save_everything(git, trimmed(message));
  if (!saved.ok() || !has_remote(git)) return saved;
  return push(git);
}

ActionResult get_changes(GitRunner& git) {
  const GitResult pulled = git.run({"pull", "--no-rebase", "--no-edit"});
  if (pulled.ok()) return {};
  return read_status(git).has_conflicts() ? ActionResult{tr("editor.vcs.conflicts")} : failure_of(pulled);
}

ActionResult restore_file(GitRunner& git, const std::string& id, const std::string& file) {
  return result_of(git.run({"checkout", id, "--", file}));
}

bool waits_to_push(GitRunner& git, const RepoStatus& status) { return only_unpushed(git, status); }

ActionResult keep_side(GitRunner& git, const std::string& file, Side side) {
  if (!side_has_copy(git, file, side)) return result_of(git.run({"rm", "--quiet", "--", file}));  // it deleted it
  const char* which = side == Side::Mine ? "--ours" : "--theirs";
  const GitResult taken = git.run({"checkout", which, "--", file});
  if (!taken.ok()) return failure_of(taken);
  return result_of(git.run({"add", "--", file}));
}

ActionResult push(GitRunner& git) {
  const GitResult pushed = git.run({"push", "--quiet", "-u", kRemoteName, "HEAD"});
  if (pushed.ok()) return {};
  if (refused_as_behind(pushed)) return {tr("editor.vcs.push_behind")};
  return refused_sign_in(pushed) ? ActionResult{tr("editor.vcs.sign_in_again")} : failure_of(pushed);
}

}  // namespace redgem::vcs
