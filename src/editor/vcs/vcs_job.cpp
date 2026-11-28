#include "editor/vcs/vcs_job.hpp"

#include <exception>
#include <system_error>
#include <utility>

#include "core/engine_thread.hpp"

namespace redgem::vcs {

// What the action's thread tells the editor's, through the job.
class VcsJob::Progress : public JobProgress {
 public:
  explicit Progress(VcsJob& job) : job_(job) {}
  void say(const char* step) override {
    const std::lock_guard<std::mutex> hold(job_.lock_);
    job_.step_ = step;
    job_.code_.reset();
  }
  void show_code(const DeviceCode& code) override {
    const std::lock_guard<std::mutex> hold(job_.lock_);
    job_.code_ = code;
  }
  bool cancelled() const override { return job_.cancelled_; }

 private:
  VcsJob& job_;
};

RepoView read_view(GitRunner& git, const std::filesystem::path& folder, const std::string& history_file) {
  RepoView view;
  view.repository = is_repository(folder);
  if (!view.repository) return view;
  view.remote = has_remote(git);
  view.status = read_status(git);
  view.history = read_history(git, kHistoryLength, history_file);
  view.unpushed = waits_to_push(git, view.status);
  return view;
}

VcsJob::VcsJob(std::filesystem::path folder, MakeGit make_git)
    : folder_(std::move(folder)), make_git_(std::move(make_git)) {}

VcsJob::~VcsJob() {
  cancel();
  wait();
}

bool VcsJob::start(Action action, std::string history_file) {
  if (busy_) return false;
  step_.clear();
  code_.reset();
  cancelled_ = false;
  try {
    launch(std::move(action), std::move(history_file));
  } catch (const std::system_error&) {
    return false;  // no thread to run on: nothing started
  }
  busy_ = true;
  return true;
}

void VcsJob::launch(Action action, std::string history_file) {
  worker_ = std::thread([this, action = std::move(action), file = std::move(history_file)] {
    run_engine_thread([&] { work(action, file); });
  });
}

std::string VcsJob::step() const {
  const std::lock_guard<std::mutex> hold(lock_);
  return step_;
}

std::optional<DeviceCode> VcsJob::device_code() const {
  const std::lock_guard<std::mutex> hold(lock_);
  return code_;
}

std::optional<JobOutcome> VcsJob::take_outcome() {
  if (!ended()) return std::nullopt;
  wait();
  busy_ = false;
  return std::exchange(outcome_, std::nullopt);
}

void VcsJob::wait() {
  if (worker_.joinable()) worker_.join();
}

bool VcsJob::ended() const {
  const std::lock_guard<std::mutex> hold(lock_);
  return outcome_.has_value();
}

// On the action's thread. An action that throws failed, with what it threw as why.
void VcsJob::work(const Action& action, const std::string& history_file) {
  JobOutcome outcome;
  const std::unique_ptr<GitRunner> git = make_git_(folder_);
  Progress progress(*this);
  try {
    outcome.result = action(*git, progress);
  } catch (const std::exception& failure) {
    outcome.result.error = failure.what();
  }
  outcome.view = read_view(*git, folder_, history_file);
  const std::lock_guard<std::mutex> hold(lock_);
  code_.reset();
  outcome_ = std::move(outcome);
}

}  // namespace redgem::vcs
