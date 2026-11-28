// Part of the Agent panel: voice input. The microphone button beside the message box (and Ctrl+Space,
// held to talk or tapped to start and stop), what it is doing under the box, the offer to download
// the speech model, and its settings. Dictated text goes into the box at its cursor, unsent.

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/ui/agent_panel.hpp"
#include "editor/ui/dpi.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/palette.hpp"
#include "editor/ui/style.hpp"
#include "editor/voice/text_insert.hpp"

namespace redgem::ui {
namespace {

using voice::VoiceStep;

constexpr const char* kPromptId = "##prompt";
constexpr const char* kOfferPopup = "###voice_offer";
constexpr float kButtonsRight = 2.0f;  // the microphone and the send button, at the right
constexpr float kOfferWidth = 420.0f;  // pixels of the download offer's text
constexpr float kComboWidth = 220.0f;  // pixels of the settings' lists
constexpr double kPulseSpeed = 6.0;    // how fast the recording dot pulses (radians a second)
constexpr float kPulseLowest = 0.35f;  // how faint it gets
constexpr float kHalf = 0.5f;

// Voice input is busy with something that is not a recording: its button waits.
bool waits(VoiceStep step) { return step != VoiceStep::Idle && step != VoiceStep::Recording; }

// Dictation going on, that Escape drops.
bool dictating(VoiceStep step) { return step == VoiceStep::Recording || step == VoiceStep::Transcribing; }

// What takes the row over the box while it goes on.
bool shows_progress(VoiceStep step) { return dictating(step) || step == VoiceStep::Downloading; }

// The last error shows in the row over the box, unless objects are attached (that row says so).
bool shows_error(const std::string& error, bool attachments) { return !error.empty() && !attachments; }

const char* model_label(const voice::SpeechModel& model) {
  if (model.id == "small") return tr("editor.voice.model_small");
  if (model.id == "base") return tr("editor.voice.model_base");
  return model.id.c_str();
}

std::string model_choice(const voice::SpeechModel& model) {
  return std::string(model_label(model)) + " (" + voice::size_text(model.bytes) + ")";
}

const char* language_label(const std::string& code) {
  for (const voice::SpeechLanguage& language : voice::speech_languages()) {
    if (code == language.code) return language.name;
  }
  return tr("editor.voice.language_auto");
}

void language_combo(voice::VoiceSettings& settings) {
  ImGui::SetNextItemWidth(ui::scaled(kComboWidth));
  if (!ImGui::BeginCombo(label_with_id("editor.voice.language", "voice_language"), language_label(settings.language))) {
    return;
  }
  if (ImGui::Selectable(tr("editor.voice.language_auto"), settings.language == voice::kAutoLanguage)) {
    settings.language = voice::kAutoLanguage;
  }
  for (const voice::SpeechLanguage& language : voice::speech_languages()) {
    if (ImGui::Selectable(language.name, settings.language == language.code)) settings.language = language.code;
  }
  ImGui::EndCombo();
}

void model_combo(voice::VoiceSettings& settings, const std::vector<voice::SpeechModel>& models) {
  ImGui::SetNextItemWidth(ui::scaled(kComboWidth));
  const std::string shown = model_choice(voice::model_named(settings.model, models));
  if (!ImGui::BeginCombo(label_with_id("editor.voice.model", "voice_model"), shown.c_str())) return;
  for (const voice::SpeechModel& model : models) {
    const bool picked = voice::model_named(settings.model, models).id == model.id;
    if (ImGui::Selectable(model_choice(model).c_str(), picked)) settings.model = model.id;
  }
  ImGui::EndCombo();
}

void draw_transcribing() {
  spinner();
  ImGui::SameLine();
  ImGui::TextColored(palette::kMuted, "%s", tr("editor.voice.transcribing"));
}

void draw_offer_text(const voice::SpeechModel& model) {
  ImGui::PushTextWrapPos(ui::scaled(kOfferWidth));
  ImGui::TextUnformatted(tr("editor.voice.offer", {{"size", voice::size_text(model.bytes)}}).c_str());
  ImGui::PopTextWrapPos();
}

float pulse(double now) {
  const float wave = static_cast<float>(std::sin(now * kPulseSpeed)) * kHalf + kHalf;
  return kPulseLowest + (1.0f - kPulseLowest) * wave;
}

}  // namespace

void AgentPanel::poll_voice() {
  if (!voice_ || ImGui::GetCurrentContext() == nullptr) return;
  const std::optional<std::string> text = voice_->poll(ImGui::GetTime());
  if (text) dictated_ = dictated_.empty() ? *text : dictated_ + ' ' + *text;
}

// Ctrl+Space while the panel has the keyboard; letting go of Space anywhere; Escape drops what is
// being dictated.
void AgentPanel::handle_voice_keys() {
  if (!voice_) return;
  const double now = ImGui::GetTime();
  if (shortcut_held_ && !ImGui::IsKeyDown(ImGuiKey_Space)) {
    shortcut_held_ = false;
    voice_->release(now);
  }
  if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) return;
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space)) {
    shortcut_held_ = true;
    let_go_of_input();
    voice_->press(now);
  }
  if (dictating(voice_->step()) && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) voice_->cancel();
}

// The box is let go of before its text changes from outside (ImGui would put back what it holds),
// and while the user dictates (so that Escape drops the recording, not the box's edits).
void AgentPanel::let_go_of_input() {
  if (ImGui::GetActiveID() == ImGui::GetID(kPromptId)) ImGui::ClearActiveID();
}

// (The box takes the keyboard back only when the panel still has it: the user may have gone on
// to another window while the speech was turned into text.)
void AgentPanel::take_dictated() {
  if (dictated_.empty()) return;
  let_go_of_input();
  const voice::Inserted inserted = voice::insert_at(input_, cursor_, dictated_);
  input_ = inserted.text;
  cursor_ = inserted.cursor;
  dictated_.clear();
  if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) return;
  place_cursor_ = inserted.cursor;
  focus_input_ = true;
}

// (Called every frame the box is typed in: where its cursor is, and where it goes after dictation.)
int AgentPanel::follow_cursor(ImGuiInputTextCallbackData* data) {
  auto* panel = static_cast<AgentPanel*>(data->UserData);
  if (panel->place_cursor_) {
    const int at = static_cast<int>(std::min<std::size_t>(*panel->place_cursor_, data->BufTextLen));
    data->CursorPos = at;
    data->SelectionStart = at;
    data->SelectionEnd = at;
    panel->place_cursor_.reset();
  }
  panel->cursor_ = static_cast<std::size_t>(data->CursorPos);
  return 0;
}

void AgentPanel::draw_voice_button() {
  if (!voice_) return;
  const float buttons = ImGui::GetFrameHeight() * editor_config::kIconButtonWidth * kButtonsRight;
  ImGui::SameLine(ImGui::GetContentRegionAvail().x - buttons - ImGui::GetStyle().ItemSpacing.x);
  const VoiceStep step = voice_->step();
  const bool recording = step == VoiceStep::Recording;
  ImGui::BeginDisabled(waits(step));
  const char* icon = recording ? ICON_FA_STOP : ICON_FA_MICROPHONE;
  if (icon_button(icon, tr(recording ? "editor.voice.stop" : "editor.voice.dictate"), recording)) {
    const double now = ImGui::GetTime();
    let_go_of_input();
    voice_->press(now);
    voice_->release(now);  // (a click is a tap: the recording goes on until the next click)
  }
  ImGui::EndDisabled();
}

// What voice input is doing, in the row over the box; false when it has nothing to say there.
bool AgentPanel::draw_voice_status() {
  if (!voice_) return false;
  const VoiceStep step = voice_->step();
  if (!shows_progress(step)) return draw_voice_error();
  if (step == VoiceStep::Recording) draw_recording();
  if (step == VoiceStep::Transcribing) draw_transcribing();
  if (step == VoiceStep::Downloading) draw_download_progress();
  return true;
}

bool AgentPanel::draw_voice_error() {
  const std::string error = voice_->error();
  if (!shows_error(error, !attached_.empty())) return false;
  ImGui::TextColored(palette::kError, "%s %s", ICON_FA_MICROPHONE_SLASH, error.c_str());
  return true;
}

void AgentPanel::draw_recording() {
  const double now = ImGui::GetTime();
  ImVec4 dot = palette::kError;
  dot.w = pulse(now);
  ImGui::TextColored(dot, "%s", ICON_FA_CIRCLE);
  ImGui::SameLine();
  const std::string time = voice::clock_text(voice_->elapsed(now));
  ImGui::TextUnformatted(tr("editor.voice.recording", {{"time", time}}).c_str());
}

void AgentPanel::draw_download_progress() {
  const voice::ModelDownload& download = *voice_->download();
  const float total = static_cast<float>(std::max<std::uint64_t>(download.total(), 1));
  const std::string text = download.state() == voice::DownloadState::Verifying
                               ? std::string(tr("editor.voice.verifying"))
                               : tr("editor.voice.downloading", {{"have", voice::size_text(download.have())},
                                                                 {"total", voice::size_text(download.total())}});
  const float room = ImGui::GetFrameHeight() * editor_config::kIconButtonWidth;
  ImGui::ProgressBar(static_cast<float>(download.have()) / total, ImVec2(-room, 0.0f), text.c_str());
  ImGui::SameLine();
  if (ImGui::SmallButton(ICON_FA_XMARK)) voice_->stop_download();
  tooltip(tr("editor.voice.stop_download"));
}

// The first time voice input is used: what it needs, how large it is, and whether to get it.
void AgentPanel::draw_voice_offer() {
  if (!voice_ || voice_->step() != VoiceStep::Offering) return;
  ImGui::OpenPopup(kOfferPopup);
  if (!ImGui::BeginPopupModal(window_title("editor.voice.offer_title", kOfferPopup), nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize)) {
    return;
  }
  draw_offer_text(voice_->model());
  if (ImGui::Button(tr("editor.voice.download"))) voice_->accept_download();
  ImGui::SameLine();
  if (ImGui::Button(tr("editor.voice.not_now"))) voice_->decline_download();
  if (voice_->step() != VoiceStep::Offering) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void AgentPanel::draw_voice_settings() {
  if (!voice_) return;
  ImGui::SeparatorText(tr("editor.voice.settings_title"));
  language_combo(settings_.voice);
  model_combo(settings_.voice, voice_->models());
  draw_model_status();
}

// Whether the model picked above is downloaded, and a button that deletes it.
void AgentPanel::draw_model_status() {
  const voice::SpeechModel& model = voice::model_named(settings_.voice.model, voice_->models());
  const char* name = model_label(model);
  if (!voice_->has_model(model)) {
    ImGui::TextColored(palette::kMuted, "%s", tr("editor.voice.model_missing", {{"model", name}}).c_str());
    return;
  }
  ImGui::TextColored(palette::kMuted, "%s", tr("editor.voice.model_present", {{"model", name}}).c_str());
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("editor.voice.remove_model"))) voice_->remove_model(model, settings_.error);
}

bool AgentPanel::keep_voice_settings() { return !voice_ || voice_->change_settings(settings_.voice, settings_.error); }

}  // namespace redgem::ui
