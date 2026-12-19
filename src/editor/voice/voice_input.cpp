#include "editor/voice/voice_input.hpp"

#include <utility>

#include "core/translations.hpp"
#include "editor/voice/http_chunk_fetcher.hpp"
#include "editor/voice/microphone.hpp"
#include "editor/voice/threaded_transcriber.hpp"
#include "editor/voice/whisper_engine.hpp"

namespace redgem::voice {
namespace {

// A download that came to its end, well or not.
bool over(DownloadState state) { return state == DownloadState::Done || state == DownloadState::Failed; }

ModelState state_of(bool present) { return present ? ModelState::Present : ModelState::Missing; }

}  // namespace

VoiceSetup standard_voice() {
  VoiceSetup setup;
  setup.settings_file = voice_settings_file();
  setup.models_folder = models_folder();
  setup.models = speech_models();
  setup.recorder = microphone;
  setup.transcriber = [](const std::filesystem::path& file) { return threaded_transcriber(whisper_engine(file)); };
  setup.fetcher = http_chunk_fetcher;
  return setup;
}

VoiceInput::VoiceInput(VoiceSetup setup)
    : setup_(std::move(setup)), settings_(read_voice_settings(setup_.settings_file)) {
  present_ = model_state(setup_.models_folder, model()) == ModelState::Present;
}

const SpeechModel& VoiceInput::model() const { return model_named(settings_.model, setup_.models); }

void VoiceInput::press(double now) {
  if (download_ || offering_) return;
  error_.clear();
  if (present_ && !model_verified()) {
    present_ = false;
    error_ = tr("editor.voice.model_changed");
    offering_ = true;  // offered for download again: what comes replaces the file that is there
    return;
  }
  if (model_step(state_of(present_), false) == ModelStep::AskFirst) {
    offering_ = true;
    return;
  }
  make_dictation();
  dictation_->press(now);
}

void VoiceInput::release(double now) {
  if (dictation_) dictation_->release(now);
}

void VoiceInput::cancel() {
  if (dictation_) dictation_->cancel();
}

// The dictation, made the first time the model is there to use.
void VoiceInput::make_dictation() {
  if (!dictation_) {
    dictation_ =
        std::make_unique<Dictation>(setup_.recorder(), setup_.transcriber(model_file(setup_.models_folder, model())));
  }
  dictation_->set_language(settings_.language);
}

std::optional<std::string> VoiceInput::poll(double now) {
  if (download_) finish_download();
  return dictation_ ? dictation_->poll(now) : std::nullopt;
}

void VoiceInput::finish_download() {
  download_->poll();
  if (download_->state() == DownloadState::Failed) error_ = download_->error();
  if (!over(download_->state())) return;
  const bool done = download_->state() == DownloadState::Done;
  download_.reset();
  present_ = model_state(setup_.models_folder, model()) == ModelState::Present;
  if (done && present_) remember_verified();  // the download checked its checksum as it finished
}

bool VoiceInput::model_verified() {
  const std::filesystem::path file = model_file(setup_.models_folder, model());
  std::error_code fs_error;
  const std::uint64_t bytes = std::filesystem::file_size(file, fs_error);
  if (fs_error) return false;
  const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, fs_error);
  if (fs_error) return false;
  if (verified_ && verified_->file == file && verified_->bytes == bytes && verified_->written == written)
    return true;
  if (file_sha256(file) != model().sha256) return false;
  verified_ = Verified{file, bytes, written};
  return true;
}

void VoiceInput::remember_verified() {
  const std::filesystem::path file = model_file(setup_.models_folder, model());
  std::error_code fs_error;
  const std::uint64_t bytes = std::filesystem::file_size(file, fs_error);
  const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, fs_error);
  if (!fs_error) verified_ = Verified{file, bytes, written};
}

void VoiceInput::accept_download() {
  offering_ = false;
  error_.clear();
  if (model_step(state_of(present_), true) != ModelStep::Download) return;
  download_ = std::make_unique<ModelDownload>(model(), setup_.models_folder, setup_.fetcher());
}

void VoiceInput::decline_download() { offering_ = false; }

void VoiceInput::stop_download() { download_.reset(); }

VoiceStep VoiceInput::step() const {
  if (offering_) return VoiceStep::Offering;
  if (download_) return VoiceStep::Downloading;
  if (!dictation_) return VoiceStep::Idle;
  switch (dictation_->state()) {
    case DictationState::Recording:
      return VoiceStep::Recording;
    case DictationState::Transcribing:
      return VoiceStep::Transcribing;
    case DictationState::Idle:
      break;
  }
  return VoiceStep::Idle;
}

double VoiceInput::elapsed(double now) const { return dictation_ ? dictation_->elapsed(now) : 0.0; }

std::string VoiceInput::error() const {
  if (!error_.empty() || !dictation_) return error_;
  return dictation_->error();
}

bool VoiceInput::change_settings(const VoiceSettings& settings, std::string& error) {
  if (!write_voice_settings(setup_.settings_file, settings, error)) return false;
  const bool other_model = model_named(settings.model, setup_.models).id != model().id;
  settings_ = settings;
  if (!other_model) return true;
  forget_dictation();
  download_.reset();
  present_ = model_state(setup_.models_folder, model()) == ModelState::Present;
  return true;
}

bool VoiceInput::has_model(const SpeechModel& model) const {
  return model_state(setup_.models_folder, model) == ModelState::Present;
}

bool VoiceInput::remove_model(const SpeechModel& removed, std::string& error) {
  const bool in_use = removed.id == model().id;
  if (in_use) forget_dictation();
  if (in_use) download_.reset();
  const bool gone = voice::remove_model(setup_.models_folder, removed, error);
  present_ = has_model(model());
  return gone;
}

// The dictation goes with its model (what it was turning into text is dropped).
void VoiceInput::forget_dictation() {
  if (dictation_) dictation_->cancel();
  dictation_.reset();
}

}  // namespace redgem::voice
