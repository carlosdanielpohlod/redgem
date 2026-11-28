#include "editor/voice/voice_settings.hpp"

#include <algorithm>
#include <system_error>

#include "app/json_file.hpp"
#include "core/files.hpp"
#include "core/platform.hpp"

namespace redgem::voice {
namespace {

constexpr const char* kSettingsFileName = "voice.json";
constexpr const char* kLanguageKey = "language";
constexpr const char* kModelKey = "model";
constexpr int kFileIndent = 2;

bool listed_language(const std::string& code) {
  if (code == kAutoLanguage) return true;
  const auto& languages = speech_languages();
  return std::any_of(languages.begin(), languages.end(),
                     [&code](const SpeechLanguage& language) { return code == language.code; });
}

// The file names a language the settings offer.
bool names_listed_language(const nlohmann::json& read) {
  return holds_text(read, kLanguageKey) && listed_language(read[kLanguageKey].get<std::string>());
}

}  // namespace

const std::vector<SpeechLanguage>& speech_languages() {
  // (Named in English, as the editor's texts are: its font has no Chinese, Japanese or Korean letters.)
  static const std::vector<SpeechLanguage> languages = {
      {"en", "English"}, {"pt", "Portuguese"}, {"es", "Spanish"}, {"fr", "French"},  {"de", "German"},
      {"it", "Italian"}, {"nl", "Dutch"},      {"pl", "Polish"},  {"ru", "Russian"}, {"uk", "Ukrainian"},
      {"tr", "Turkish"}, {"ja", "Japanese"},   {"ko", "Korean"},  {"zh", "Chinese"},
  };
  return languages;
}

std::filesystem::path voice_settings_file() { return platform::user_data_dir() / kSettingsFileName; }

VoiceSettings read_voice_settings(const std::filesystem::path& file) {
  const nlohmann::json read = read_json_file(file);
  VoiceSettings settings;
  if (names_listed_language(read)) settings.language = read[kLanguageKey].get<std::string>();
  if (holds_text(read, kModelKey)) settings.model = read[kModelKey].get<std::string>();
  return settings;
}

bool write_voice_settings(const std::filesystem::path& file, const VoiceSettings& settings, std::string& error) {
  const nlohmann::json written = {{kLanguageKey, settings.language}, {kModelKey, settings.model}};
  std::error_code fs_error;
  std::filesystem::create_directories(file.parent_path(), fs_error);
  return write_text_file(file, written.dump(kFileIndent) + "\n", error);
}

}  // namespace redgem::voice
