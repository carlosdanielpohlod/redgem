#include "editor/vcs/git_runner.hpp"

#include <array>
#include <future>
#include <system_error>
#include <utility>

#include "core/platform.hpp"
#include "editor/agent/child_process.hpp"
#include "editor/agent/program_search.hpp"

namespace redgem::vcs {
namespace {

namespace fs = std::filesystem;

constexpr const char* kGitProgram = "git";
constexpr const char* kLfsProgram = "git-lfs";
constexpr const char* kPathVariable = "PATH";
constexpr std::size_t kReadChunk = 4096;
// What keeps git from waiting on a terminal or a window for an answer nobody gives.
constexpr const char* kNoPromptVariable = "GIT_TERMINAL_PROMPT";
constexpr const char* kOff = "0";
// git's messages in English, whatever the system's language, so that they read the same.
constexpr const char* kLanguageVariable = "LC_ALL";
constexpr const char* kPlainLanguage = "C";
// A transfer slower than 1 KB a second for a minute is given up: a stalled push or pull ends
// with an error instead of keeping the panel (and an editor that closes) waiting.
constexpr const char* kLowSpeedLimitVariable = "GIT_HTTP_LOW_SPEED_LIMIT";
constexpr const char* kLowSpeedBytes = "1000";
constexpr const char* kLowSpeedTimeVariable = "GIT_HTTP_LOW_SPEED_TIME";
constexpr const char* kLowSpeedSeconds = "60";

using Reader = std::size_t (agent::ChildProcess::*)(char*, std::size_t);

std::string read_all(agent::ChildProcess& child, Reader read) {
  std::string text;
  std::array<char, kReadChunk> buffer{};
  for (std::size_t got = 0; (got = (child.*read)(buffer.data(), buffer.size())) > 0;) text.append(buffer.data(), got);
  return text;
}

// PATH with git-lfs's folder first: git finds it there even when only a login shell's PATH has it.
std::string path_with_lfs() {
  const std::string path = platform::environment(kPathVariable);
  const fs::path lfs = agent::find_program(kLfsProgram);
  return lfs.empty() ? path : agent::search_path_with(lfs.parent_path(), path);
}

std::vector<agent::EnvironmentVariable> environment() {
  return {{kNoPromptVariable, kOff},
          {kLanguageVariable, kPlainLanguage},
          {kPathVariable, path_with_lfs()},
          {kLowSpeedLimitVariable, kLowSpeedBytes},
          {kLowSpeedTimeVariable, kLowSpeedSeconds}};
}

GitResult ended(agent::ChildProcess& child, const std::string& input) {
  GitResult result;
  auto errors = std::async(std::launch::async, [&child] { return read_all(child, &agent::ChildProcess::read_errors); });
  auto output = std::async(std::launch::async, [&child] { return read_all(child, &agent::ChildProcess::read_output); });
  if (!input.empty()) child.write(input);
  child.close_input();
  result.output = output.get();
  result.errors = errors.get();
  result.exit_code = child.wait_for_exit();
  return result;
}

class SystemGit : public GitRunner {
 public:
  SystemGit(fs::path program, fs::path folder) : program_(std::move(program)), folder_(std::move(folder)) {}

  GitResult run(const std::vector<std::string>& arguments, const std::string& input) override {
    std::vector<std::string> in_folder{"-C", folder_.string()};
    in_folder.insert(in_folder.end(), arguments.begin(), arguments.end());
    return run_program(program_, in_folder, input);
  }

 private:
  fs::path program_;
  fs::path folder_;
};

}  // namespace

GitResult run_program(const fs::path& program, const std::vector<std::string>& arguments, const std::string& input) {
  GitResult failed;
  const agent::ProgramCall call{program.string(), arguments, environment()};
  std::unique_ptr<agent::ChildProcess> child = agent::ChildProcess::start(call, failed.errors);
  return child ? ended(*child, input) : failed;
}

std::unique_ptr<GitRunner> system_git(const fs::path& folder) {
  return std::make_unique<SystemGit>(agent::find_program(kGitProgram), folder);
}

GitTools find_git_tools() {
  GitTools tools;
  tools.git = agent::find_program(kGitProgram);
  if (tools.git.empty()) return tools;
  std::error_code error;
  const fs::path here = fs::current_path(error);  // (any folder: `git lfs version` reads none)
  tools.lfs = SystemGit(tools.git, error ? fs::path(".") : here).run({"lfs", "version"}, "").ok();
  return tools;
}

const char* missing_tool_message(const GitTools& tools) {
  if (tools.git.empty()) return "editor.vcs.git_missing";
  return tools.lfs ? "" : "editor.vcs.lfs_missing";
}

}  // namespace redgem::vcs
