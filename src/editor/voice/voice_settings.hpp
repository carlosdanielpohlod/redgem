#pragma once

// What the user chose for voice input in the Agent panel's settings, kept in voice.json in the
// user's RedGem data folder.

#include <filesystem>
#include <string>
#include <vector>

namespace redgem::voice {

inline constexpr const char* kAutoLanguage = "auto";

struct VoiceSettings {
  std::string language = kAutoLanguage;  // "auto" (the model tells), or a language's code ("pt")
  std::string model;                     // a speech model's id; empty: the default one
};

// A language speech can be in, as the settings list them: its code and its name.
struct SpeechLanguage {
  const char* code;
  const char* name;
};
// The languages offered besides "auto" (the model knows more: these are the ones people pick most).
const std::vector<SpeechLanguage>& speech_languages();

std::filesystem::path voice_settings_file();
// What the file says; the defaults for what it does not (or names no language listed).
VoiceSettings read_voice_settings(const std::filesystem::path& file);
bool write_voice_settings(const std::filesystem::path& file, const VoiceSettings& settings, std::string& error);

}  // namespace redgem::voice
