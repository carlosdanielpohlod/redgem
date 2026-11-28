#pragma once

// How the editor runs git: the system's own `git` (and `git-lfs`), as child processes, in the
// game's folder. Behind an interface, so that tests can stand in for it.

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace redgem::vcs {

// How one git command ended.
struct GitResult {
  int exit_code = -1;  // 0 when it succeeded
  std::string output;  // its standard output
  std::string errors;  // its standard error
  bool ok() const { return exit_code == 0; }
};

class GitRunner {
 public:
  virtual ~GitRunner() = default;
  // Runs `git <arguments>` in the game's folder, with `input` on its standard input. Waits for it
  // to end: called off the editor's thread.
  virtual GitResult run(const std::vector<std::string>& arguments, const std::string& input = "") = 0;
};

// Runs `program` with `arguments` (and `input` on its standard input), never asking for anything on a
// terminal, and waits for it to end.
GitResult run_program(const std::filesystem::path& program, const std::vector<std::string>& arguments,
                      const std::string& input = "");

// The system's git, run in `folder`. It never asks for anything on a terminal (it has none): a
// command that would ask fails instead.
std::unique_ptr<GitRunner> system_git(const std::filesystem::path& folder);

// The programs version control needs, as found on this machine (the login shell's PATH too).
struct GitTools {
  std::filesystem::path git;  // empty when not found
  bool lfs = false;           // whether `git lfs` works
  bool usable() const { return !git.empty() && lfs; }
};
GitTools find_git_tools();

// The key of the text that says what is missing and how to install it; empty when nothing is.
const char* missing_tool_message(const GitTools& tools);

}  // namespace redgem::vcs
