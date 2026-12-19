#pragma once

// Voice input as the Agent panel uses it: the model it needs (offered for download, with its size,
// before anything is downloaded), the dictation, and the settings, together. Its pieces come from
// a VoiceSetup: the real ones in the editor, fakes in the tests (no microphone, no model, no web).

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/voice/dictation.hpp"
#include "editor/voice/model_download.hpp"
#include "editor/voice/speech_models.hpp"
#include "editor/voice/voice_settings.hpp"

namespace redgem::voice {

struct VoiceSetup {
  std::filesystem::path settings_file;  // empty: no voice input (the panel shows no microphone)
  std::filesystem::path models_folder;
  std::vector<SpeechModel> models;  // never empty: the first is the default
  std::function<std::unique_ptr<Recorder>()> recorder;
  std::function<std::unique_ptr<Transcriber>(const std::filesystem::path& model_file)> transcriber;
  std::function<std::unique_ptr<ChunkFetcher>()> fetcher;
};

// The editor's: the default microphone, whisper.cpp, the web, and the user's RedGem data folder.
VoiceSetup standard_voice();

// What voice input is doing, as the panel shows it.
enum class VoiceStep {
  Idle,
  Offering,     // asking whether to download the model
  Downloading,  // see download()
  Recording,
  Transcribing,
};

class VoiceInput {
 public:
  explicit VoiceInput(VoiceSetup setup);

  // The microphone button or the shortcut pressed, and the shortcut let go (see Dictation). With
  // no model yet, a press offers to download it.
  void press(double now);
  void release(double now);
  // Escape: the recording is dropped (or the text being made of it).
  void cancel();
  // Once a frame: the download goes on; the dictated text, once it is ready.
  std::optional<std::string> poll(double now);

  void accept_download();
  void decline_download();
  void stop_download();

  VoiceStep step() const;
  double elapsed(double now) const;
  // What went wrong last (a download, the microphone, the model); empty when nothing did.
  std::string error() const;
  const ModelDownload* download() const { return download_.get(); }
  const SpeechModel& model() const;
  bool model_present() const { return present_; }
  const std::vector<SpeechModel>& models() const { return setup_.models; }

  const VoiceSettings& settings() const { return settings_; }
  // Keeps new settings (in their file): a model chosen anew is used from the next recording on.
  bool change_settings(const VoiceSettings& settings, std::string& error);
  // Whether a model is downloaded.
  bool has_model(const SpeechModel& model) const;
  // Deletes a model's file (when it is the one in use, it is offered for download again on the
  // next use).
  bool remove_model(const SpeechModel& model, std::string& error);

 private:
  void make_dictation();
  void finish_download();
  void forget_dictation();
  // Whether the model file on disk is the model its checksum says, checked before it is first
  // used and again when the file's size or written time has changed since (a model changed on
  // disk after its download is not used as it is).
  bool model_verified();
  void remember_verified();

  // The model file last found to match its checksum, as it was then.
  struct Verified {
    std::filesystem::path file;
    std::uint64_t bytes = 0;
    std::filesystem::file_time_type written{};
  };
  std::optional<Verified> verified_;

  VoiceSetup setup_;
  VoiceSettings settings_;
  bool present_ = false;
  bool offering_ = false;
  std::unique_ptr<ModelDownload> download_;
  std::unique_ptr<Dictation> dictation_;
  std::string error_;
};

}  // namespace redgem::voice
