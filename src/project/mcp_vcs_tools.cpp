#include "project/mcp_vcs_tools.hpp"

#include <memory>
#include <string>

#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/repo_actions.hpp"

namespace redgem::tools::mcp {
namespace {

constexpr std::size_t kShortId = 7;  // a version's hash as git shows it short
constexpr const char* kNotRepository =
    "the game has no version control yet: set it up in the editor's Changes panel (Set up version control)";
constexpr const char* kNoGit = "git is not installed (see docs/install.md, Version control)";

const char* change_word(vcs::FileChange change) {
  switch (change) {
    case vcs::FileChange::Added:
      return "added";
    case vcs::FileChange::Deleted:
      return "deleted";
    case vcs::FileChange::Renamed:
      return "renamed";
    case vcs::FileChange::Untracked:
      return "new";
    case vcs::FileChange::Conflicted:
      return "conflict";
    case vcs::FileChange::Modified:
      return "changed";
  }
  return "changed";
}

// Why the tools cannot work on the game's folder; empty when they can.
std::string unusable(const Options& options) {
  if (vcs::find_git_tools().git.empty()) return kNoGit;
  return vcs::is_repository(options.game) ? "" : kNotRepository;
}

std::string branch_line(const vcs::RepoStatus& status, bool remote) {
  std::string line = "branch " + (status.branch.empty() ? std::string("(none)") : status.branch);
  if (!remote) return line + " (not published)\n";
  return line + " (" + std::to_string(status.ahead) + " to push, " + std::to_string(status.behind) + " to pull)\n";
}

std::string file_line(const vcs::ChangedFile& file) {
  std::string line = std::string(change_word(file.change)) + " " + file.path;
  if (!file.old_path.empty()) line += " (was " + file.old_path + ")";
  return line + "\n";
}

std::string version_line(const vcs::Version& version) {
  return version.id.substr(0, kShortId) + " " + version.author + ": " + version.message + "\n";
}

}  // namespace

Json vcs_status_tool(const Options& options, const Json&) {
  const std::string problem = unusable(options);
  if (!problem.empty()) return tool_result(problem, true);
  const std::unique_ptr<vcs::GitRunner> git = vcs::system_git(options.game);
  const vcs::RepoStatus status = vcs::read_status(*git);
  std::string text = branch_line(status, vcs::has_remote(*git));
  for (const vcs::ChangedFile& file : status.files) text += file_line(file);
  if (status.clean()) text += "no changes since the last version\n";
  return tool_result(text);
}

Json vcs_history_tool(const Options& options, const Json& args) {
  const std::string problem = unusable(options);
  if (!problem.empty()) return tool_result(problem, true);
  const std::unique_ptr<vcs::GitRunner> git = vcs::system_git(options.game);
  const int limit = args.value("limit", vcs::kHistoryLength);
  std::string text;
  for (const vcs::Version& version : vcs::read_history(*git, limit, args.value("file", std::string()))) {
    text += version_line(version);
  }
  return tool_result(text.empty() ? "no versions yet\n" : text);
}

Json vcs_commit_tool(const Options& options, const Json& args) {
  const std::string problem = unusable(options);
  if (!problem.empty()) return tool_result(problem, true);
  const std::unique_ptr<vcs::GitRunner> git = vcs::system_git(options.game);
  const vcs::ActionResult saved = vcs::save_version(*git, options.game, args.at("message").get<std::string>());
  if (!saved.ok()) return tool_result(saved.error, true);
  const std::vector<vcs::Version> last = vcs::read_history(*git, 1);
  const std::string pushed = vcs::has_remote(*git) ? " and pushed" : "";
  return tool_result("saved" + pushed + ": " + (last.empty() ? std::string("\n") : version_line(last.front())));
}

}  // namespace redgem::tools::mcp
