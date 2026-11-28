#pragma once

// Version control on a thread of its own, so the editor keeps drawing while git works (a push of a
// game's models takes minutes). As a build does (build_job.hpp): the editor's thread starts one
// action at a time, asks how it goes every frame, and takes how it ended. The action's thread works
// only with git on the files on disk, never on the scene.

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/git_status.hpp"
#include "editor/vcs/github.hpp"
#include "editor/vcs/repo_actions.hpp"

namespace redgem::vcs {

// What the Changes panel shows of the repository, read at the end of every action.
struct RepoView {
  bool repository = false;  // the folder is a repository
  bool remote = false;      // it has a remote to push to
  bool unpushed = false;    // nothing changed, and versions wait to be pushed (waits_to_push)
  RepoStatus status;
  std::vector<Version> history;
};

// Reads the view of the repository in `folder` with `git`: its history only of `history_file`
// when that is given.
RepoView read_view(GitRunner& git, const std::filesystem::path& folder, const std::string& history_file = "");

// What an action can tell while it runs.
class JobProgress {
 public:
  virtual ~JobProgress() = default;
  virtual void say(const char* step) = 0;              // a key of the editor's texts
  virtual void show_code(const DeviceCode& code) = 0;  // the sign-in code to show
  virtual bool cancelled() const = 0;                  // the user gave up waiting
};

struct JobOutcome {
  ActionResult result;
  RepoView view;
};

class VcsJob {
 public:
  using MakeGit = std::function<std::unique_ptr<GitRunner>(const std::filesystem::path& folder)>;
  using Action = std::function<ActionResult(GitRunner& git, JobProgress& progress)>;

  // Actions run git in `folder` through what `make_git` makes (the system's git, or a test's).
  VcsJob(std::filesystem::path folder, MakeGit make_git);
  ~VcsJob();  // waits for an action that still runs
  VcsJob(const VcsJob&) = delete;
  VcsJob& operator=(const VcsJob&) = delete;

  // Runs `action`, then reads the repository's view (with the history of `history_file` alone
  // when given). False, and nothing started, while another action runs, or when the system gives
  // no thread.
  bool start(Action action, std::string history_file = "");
  bool busy() const { return busy_; }
  // The step the action said it began last (a key; empty before the first).
  std::string step() const;
  // The sign-in code to show while the action waits for the user; nullopt when none.
  std::optional<DeviceCode> device_code() const;
  // Asks a sign-in that waits for the user to give up.
  void cancel() { cancelled_ = true; }
  // How the action ended, once it has; nullopt while it runs, and when none was started.
  std::optional<JobOutcome> take_outcome();
  void wait();

 private:
  class Progress;
  // Starts the action's thread; throws std::system_error when the system gives none.
  void launch(Action action, std::string history_file);
  void work(const Action& action, const std::string& history_file);
  bool ended() const;

  std::filesystem::path folder_;
  MakeGit make_git_;
  bool busy_ = false;  // the editor's thread's alone
  std::atomic<bool> cancelled_{false};
  mutable std::mutex lock_;  // guards the three below, which both threads use
  std::string step_;
  std::optional<DeviceCode> code_;
  std::optional<JobOutcome> outcome_;
  std::thread worker_;
};

}  // namespace redgem::vcs
