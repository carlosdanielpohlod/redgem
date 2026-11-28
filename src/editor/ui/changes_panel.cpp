#include "editor/ui/changes_panel.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <raylib.h>

#include <chrono>
#include <cstdint>
#include <ctime>
#include <system_error>
#include <thread>
#include <utility>

#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/style.hpp"
#include "editor/agent/child_process.hpp"
#include "editor/vcs/publish.hpp"

namespace redgem::ui {
namespace {

using editor_config::kChangesTitle;
using editor_config::kChangesWindow;

constexpr float kMessageLines = 3.0f;                          // the commit message box's height, in lines
constexpr auto kCancelCheck = std::chrono::milliseconds(100);  // how often a sign-in wait looks for Cancel
constexpr int kDateTextSize = 32;
constexpr const char* kDateFormat = "%Y-%m-%d %H:%M";
constexpr const char* kWorking = "...";  // before an action names its first step

std::string date_text(std::int64_t seconds) {
  const std::time_t when = static_cast<std::time_t>(seconds);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &when);
#else
  localtime_r(&when, &local);
#endif
  char text[kDateTextSize];
  std::strftime(text, sizeof(text), kDateFormat, &local);
  return text;
}

// Waits `seconds`, in slices, giving up as soon as `progress` is cancelled.
void sleep_unless_cancelled(int seconds, const vcs::JobProgress& progress) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  while (std::chrono::steady_clock::now() < until && !progress.cancelled()) std::this_thread::sleep_for(kCancelCheck);
}

// The sign-in, from the action's thread: its code goes to the panel to show.
std::string sign_in_with(vcs::WebClient& web, vcs::JobProgress& progress) {
  const vcs::DeviceWait wait{[&progress](int seconds) { sleep_unless_cancelled(seconds, progress); },
                             [&progress] { return progress.cancelled(); }};
  return vcs::sign_in(web, [&progress](const vcs::DeviceCode& code) { progress.show_code(code); }, wait);
}

bool file_exists(const std::filesystem::path& file) {
  std::error_code error;
  return std::filesystem::exists(file, error);
}

bool is_conflict(const vcs::ChangedFile& file) { return file.change == vcs::FileChange::Conflicted; }

}  // namespace

ChangesPanel::ChangesPanel(ChangesPanelSetup setup)
    : setup_(std::move(setup)),
      job_(setup_.game, setup_.make_git),
      repository_name_(vcs::repository_name(setup_.game.filename().string())) {}

bool ChangesPanel::run(vcs::VcsJob::Action action) {
  if (!job_.start(std::move(action), history_file_)) return false;
  error_.clear();
  return true;
}

void ChangesPanel::poll() {
  std::optional<vcs::JobOutcome> outcome = job_.take_outcome();
  if (!outcome) return;
  view_ = std::move(outcome->view);
  error_ = outcome->result.error;
  note_ = outcome->result.note;
  missing_tool_ = vcs::missing_tool_message(*tools_);
}

bool ChangesPanel::refresh() {
  looked_ = true;
  return run([tools = tools_, find = setup_.find_tools](vcs::GitRunner&, vcs::JobProgress& progress) {
    progress.say("editor.vcs.step_look");
    if (!tools->usable()) *tools = find();
    return vcs::ActionResult{};
  });
}

bool ChangesPanel::set_up() {
  return run([folder = setup_.game](vcs::GitRunner& git, vcs::JobProgress& progress) {
    progress.say("editor.vcs.step_set_up");
    return vcs::set_up(git, folder);
  });
}

bool ChangesPanel::publish(const std::string& name, bool is_private) {
  const vcs::PublishRequest request{vcs::repository_name(name), is_private};
  return run(
      [folder = setup_.game, make_web = setup_.make_web, request](vcs::GitRunner& git, vcs::JobProgress& progress) {
        const std::unique_ptr<vcs::WebClient> web = make_web();
        const vcs::PublishHooks hooks{[&] { return sign_in_with(*web, progress); },
                                      [&progress](const char* step) { progress.say(step); }, agent::find_program,
                                      file_exists};
        return vcs::publish(git, *web, folder, request, hooks);
      });
}

bool ChangesPanel::save_version(const std::string& message) {
  if (job_.busy()) return false;
  if (setup_.save_open_work) setup_.save_open_work();
  return run([folder = setup_.game, message](vcs::GitRunner& git, vcs::JobProgress& progress) {
    progress.say("editor.vcs.step_save");
    return vcs::save_version(git, folder, message);
  });
}

bool ChangesPanel::get_changes() {
  return run([](vcs::GitRunner& git, vcs::JobProgress& progress) {
    progress.say("editor.vcs.step_pull");
    return vcs::get_changes(git);
  });
}

bool ChangesPanel::restore(const std::string& version, const std::string& file) {
  return run([version, file](vcs::GitRunner& git, vcs::JobProgress&) { return vcs::restore_file(git, version, file); });
}

bool ChangesPanel::keep(const std::string& file, vcs::Side side) {
  return run([file, side](vcs::GitRunner& git, vcs::JobProgress&) { return vcs::keep_side(git, file, side); });
}

void ChangesPanel::show_history_of(const std::string& file) {
  history_file_ = file;
  refresh();
}

void ChangesPanel::draw() {
  ImGui::Begin(window_title(kChangesTitle, kChangesWindow));
  if (!looked_) refresh();
  draw_progress();
  draw_messages();
  if (!missing_tool_.empty()) {
    ImGui::TextWrapped("%s", tr(missing_tool_.c_str()));
    if (ImGui::Button(icon_label(ICON_FA_ARROWS_ROTATE, "editor.vcs.refresh"))) refresh();
  } else if (looked_) {
    ImGui::BeginDisabled(job_.busy());
    draw_body();
    ImGui::EndDisabled();
  }
  ImGui::End();
}

void ChangesPanel::draw_messages() {
  if (!error_.empty()) ImGui::TextColored(error_color(), "%s", error_.c_str());
  if (!note_.empty()) ImGui::TextWrapped("%s", note_.c_str());
}

void ChangesPanel::draw_body() {
  if (!view_.repository) return draw_set_up();
  if (view_.remote) {
    draw_remote_bar();
  } else {
    draw_publish();
  }
  draw_changed_files();
  draw_save();
  draw_history();
}

void ChangesPanel::draw_progress() {
  if (!job_.busy()) return;
  const std::string step = job_.step();
  ImGui::TextColored(muted_color(), "%s", step.empty() ? kWorking : tr(step.c_str()));
  const std::optional<vcs::DeviceCode> code = job_.device_code();
  if (!code) return;
  ImGui::TextWrapped("%s", tr("editor.vcs.device_code_hint"));
  ImGui::TextColored(accent_color(), "%s", code->user_code.c_str());
  if (ImGui::Button(icon_label(ICON_FA_GLOBE, "editor.vcs.open_github"))) OpenURL(vcs::kDeviceLoginUrl);
  ImGui::SameLine();
  if (ImGui::Button(cancel_label())) cancel_sign_in();
}

void ChangesPanel::draw_set_up() {
  ImGui::TextWrapped("%s", tr("editor.vcs.not_a_repository"));
  if (ImGui::Button(icon_label(ICON_FA_CODE_BRANCH, "editor.vcs.set_up"))) set_up();
}

void ChangesPanel::draw_publish() {
  ImGui::TextWrapped("%s", tr("editor.vcs.not_published"));
  ImGui::InputText(tr("editor.vcs.repository_name"), &repository_name_);
  ImGui::Checkbox(tr("editor.vcs.private"), &is_private_);
  if (ImGui::Button(icon_label(ICON_FA_CLOUD_ARROW_UP, "editor.vcs.publish"))) publish(repository_name_, is_private_);
  ImGui::Separator();
}

void ChangesPanel::draw_remote_bar() {
  const vcs::RepoStatus& status = view_.status;
  ImGui::TextColored(muted_color(), "%s",
                     tr("editor.vcs.branch", {{"branch", status.branch},
                                              {"ahead", std::to_string(status.ahead)},
                                              {"behind", std::to_string(status.behind)}})
                         .c_str());
  ImGui::SameLine();
  if (ImGui::Button(icon_label(ICON_FA_CLOUD_ARROW_DOWN, "editor.vcs.get_changes"))) get_changes();
  ImGui::SameLine();
  if (ImGui::Button(icon_label(ICON_FA_ARROWS_ROTATE, "editor.vcs.refresh"))) refresh();
  ImGui::SameLine();
  if (ImGui::Button(icon_label(ICON_FA_GLOBE, "editor.vcs.sign_in_button"))) publish(repository_name_, is_private_);
  ImGui::Separator();
}

void ChangesPanel::draw_changed_files() {
  if (view_.status.clean()) ImGui::TextColored(muted_color(), "%s", tr("editor.vcs.no_changes"));
  for (const vcs::ChangedFile& file : view_.status.files) {
    ImGui::PushID(file.path.c_str());
    ImGui::TextUnformatted(vcs::change_letter(file.change));
    ImGui::SameLine();
    if (ImGui::Selectable(file.path.c_str(), history_file_ == file.path)) show_history_of(file.path);
    if (is_conflict(file)) draw_conflict(file.path);
    ImGui::PopID();
  }
}

// A file both sides changed is kept whole from one side: nothing merges it.
void ChangesPanel::draw_conflict(const std::string& file) {
  if (ImGui::SmallButton(tr("editor.vcs.keep_mine"))) keep(file, vcs::Side::Mine);
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("editor.vcs.keep_theirs"))) keep(file, vcs::Side::Theirs);
}

void ChangesPanel::draw_save() {
  ImGui::Separator();
  if (view_.unpushed && ImGui::Button(icon_label(ICON_FA_CLOUD_ARROW_UP, "editor.vcs.send"))) save_version("");
  const ImVec2 size(-1.0f, ImGui::GetTextLineHeightWithSpacing() * kMessageLines);
  ImGui::InputTextMultiline("##vcs_message", &message_, size);
  ImGui::BeginDisabled(message_.empty());
  if (ImGui::Button(icon_label(ICON_FA_FLOPPY_DISK, "editor.vcs.save_version")) && save_version(message_)) {
    message_.clear();
  }
  ImGui::EndDisabled();
}

void ChangesPanel::draw_history() {
  ImGui::SeparatorText(tr("editor.vcs.history"));
  if (!history_file_.empty()) {
    ImGui::TextColored(muted_color(), "%s", history_file_.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("editor.vcs.all_files"))) show_history_of("");
  }
  for (const vcs::Version& version : view_.history) {
    ImGui::PushID(version.id.c_str());
    ImGui::TextUnformatted(version.message.c_str());
    ImGui::TextColored(muted_color(), "%s, %s", version.author.c_str(), date_text(version.time).c_str());
    if (!history_file_.empty() && ImGui::SmallButton(tr("editor.vcs.restore"))) restore(version.id, history_file_);
    ImGui::PopID();
  }
}

}  // namespace redgem::ui
