#pragma once

// The Changes panel: the game saved to GitHub without knowing Git. It sets the game's folder up as
// a repository, publishes it to GitHub, lists what changed, saves a version (commit and push), gets
// the changes others pushed (pull), lists the last versions and puts a file back as one was, and
// ends a conflict on a binary (a scene, a model) with mine or theirs, never a merge. Git runs on a
// thread of its own (vcs/vcs_job.hpp): the panel shows its step, and its error when it fails.

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/vcs_job.hpp"

namespace redgem::ui {

struct ChangesPanelSetup {
  std::filesystem::path game;
  // Saves the open scene when it has unsaved changes: a version holds what is on disk.
  std::function<void()> save_open_work;
  // How git is run (the system's, or a test's), and how GitHub is reached and signed in to.
  vcs::VcsJob::MakeGit make_git = vcs::system_git;
  std::function<std::unique_ptr<vcs::WebClient>()> make_web = vcs::https_client;
  // Looks for git and git-lfs (on the action's thread: it may ask the login shell).
  std::function<vcs::GitTools()> find_tools = vcs::find_git_tools;
};

class ChangesPanel {
 public:
  explicit ChangesPanel(ChangesPanelSetup setup);

  // Takes in how a finished action went; once a frame, whether the panel is shown or not.
  void poll();
  // The dockable window.
  void draw();

  // What its buttons do, for the editor's tests as much as for the buttons.
  bool refresh();
  bool set_up();
  bool publish(const std::string& name, bool is_private);
  bool save_version(const std::string& message);
  bool get_changes();
  bool restore(const std::string& version, const std::string& file);
  bool keep(const std::string& file, vcs::Side side);
  // The history lists the versions of `file` alone (all of them when empty).
  void show_history_of(const std::string& file);
  void cancel_sign_in() { job_.cancel(); }

  bool busy() const { return job_.busy(); }
  const vcs::RepoView& view() const { return view_; }
  // How many files changed since the last saved version, as the panel last looked (its rail badge).
  std::size_t pending_changes() const { return view_.status.files.size(); }
  const std::string& error() const { return error_; }
  // The text key of what is missing (git or git-lfs); empty once both were found.
  const std::string& missing_tool() const { return missing_tool_; }
  void wait() { job_.wait(); }

 private:
  bool run(vcs::VcsJob::Action action);
  void draw_body();
  void draw_messages();
  void draw_progress();
  void draw_set_up();
  void draw_publish();
  void draw_remote_bar();
  void draw_changed_files();
  void draw_conflict(const std::string& file);
  void draw_save();
  void draw_history();

  ChangesPanelSetup setup_;
  vcs::VcsJob job_;
  vcs::RepoView view_;
  std::string error_;
  std::string note_;          // what the last action wants the user to know (how long a sign-in lasts)
  std::string missing_tool_;  // set from the tools found by the first refresh
  bool looked_ = false;       // the first refresh was asked for
  std::shared_ptr<vcs::GitTools> tools_ = std::make_shared<vcs::GitTools>();
  std::string message_;
  std::string repository_name_;
  bool is_private_ = true;
  std::string history_file_;  // the history lists this file's versions alone, when set
};

}  // namespace redgem::ui
