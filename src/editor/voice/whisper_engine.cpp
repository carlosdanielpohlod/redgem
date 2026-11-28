#include "editor/voice/whisper_engine.hpp"

#include <algorithm>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "core/translations.hpp"

#ifdef REDGEM_VOICE
#include <whisper.h>
#endif

namespace redgem::voice {

#ifdef REDGEM_VOICE

namespace {

// Speech shorter than this is padded with silence: the model hears a too short piece badly.
constexpr std::size_t kShortestAudio = kSampleRate;
// The processors the model is run on: all but two (the editor's), within these bounds.
constexpr unsigned kProcessorsLeft = 2;
constexpr unsigned kMostThreads = 8;

int speech_threads() {
  const unsigned processors = std::thread::hardware_concurrency();
  const unsigned spare = processors > kProcessorsLeft ? processors - kProcessorsLeft : 1;
  return static_cast<int>(std::min(spare, kMostThreads));
}

// whisper.cpp and ggml say what they do on the standard error stream: only their errors go to the
// editor's log.
void log_errors(ggml_log_level level, const char* text, void* /*user*/) {
  if (level == GGML_LOG_LEVEL_ERROR) log::warning(std::string("speech to text: ") + text);
}

void quiet_logs() {
  static std::once_flag once;
  std::call_once(once, [] { whisper_log_set(log_errors, nullptr); });
}

// The model is read through a stream of the engine's (a path in any language opens on Windows too).
std::size_t read_model(void* stream, void* output, std::size_t size) {
  auto& in = *static_cast<std::ifstream*>(stream);
  in.read(static_cast<char*>(output), static_cast<std::streamsize>(size));
  return static_cast<std::size_t>(in.gcount());
}
bool model_ended(void* stream) { return static_cast<std::ifstream*>(stream)->eof(); }
void keep_open(void* /*stream*/) {}

whisper_context* load_model(const std::filesystem::path& file) {
  quiet_logs();
  std::ifstream in(file, std::ios::binary);
  if (!in) return nullptr;
  whisper_model_loader loader{&in, read_model, model_ended, keep_open};
  whisper_context_params params = whisper_context_default_params();
  params.use_gpu = false;
  return whisper_init_with_params(&loader, params);
}

bool stop_asked(void* stop) { return static_cast<const std::atomic<bool>*>(stop)->load(); }

whisper_full_params speech_params(const std::string& language, const std::atomic<bool>& stop) {
  whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
  params.n_threads = speech_threads();
  params.language = language.c_str();
  params.no_timestamps = true;
  params.print_progress = false;
  params.print_realtime = false;
  params.print_timestamps = false;
  params.suppress_nst = true;
  params.abort_callback = stop_asked;
  params.abort_callback_user_data = const_cast<std::atomic<bool>*>(&stop);
  return params;
}

std::string segments_text(whisper_context* context) {
  std::string text;
  const int segments = whisper_full_n_segments(context);
  for (int segment = 0; segment < segments; ++segment) text += whisper_full_get_segment_text(context, segment);
  return text;
}

// ggml is built for the instructions every x86-64 processor since 2013 has (see
// cmake/Dependencies.cmake): one without them would crash the editor, so it is asked first.
bool processor_fits() {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
  return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("f16c") &&
         __builtin_cpu_supports("bmi2");
#else
  return true;
#endif
}

// A loaded model, freed with the engine.
struct LoadedModel {
  std::filesystem::path file;
  whisper_context* context = nullptr;
  ~LoadedModel() {
    if (context != nullptr) whisper_free(context);
  }
};

// The model, read the first time; false when it cannot be.
bool loaded(LoadedModel& model) {
  if (model.context == nullptr) model.context = load_model(model.file);
  return model.context != nullptr;
}

Transcript transcribe(LoadedModel& model, std::vector<float> audio, const std::string& language,
                      const std::atomic<bool>& stop) {
  if (!processor_fits()) return {"", tr("editor.voice.processor_too_old")};
  if (!loaded(model)) return {"", tr("editor.voice.model_unreadable")};
  if (stop) return {};
  if (audio.size() < kShortestAudio) audio.resize(kShortestAudio, 0.0f);
  const whisper_full_params params = speech_params(language, stop);
  if (whisper_full(model.context, params, audio.data(), static_cast<int>(audio.size())) != 0) {
    return {"", tr("editor.voice.transcribe_failed")};
  }
  return {segments_text(model.context), ""};
}

}  // namespace

bool speech_built_in() { return true; }

SpeechEngine whisper_engine(std::filesystem::path model_file) {
  auto model = std::make_shared<LoadedModel>();
  model->file = std::move(model_file);
  return [model](const std::vector<float>& audio, const std::string& language, const std::atomic<bool>& stop) {
    return transcribe(*model, audio, language, stop);
  };
}

#else

bool speech_built_in() { return false; }

SpeechEngine whisper_engine(std::filesystem::path /*model_file*/) {
  return [](const std::vector<float>&, const std::string&, const std::atomic<bool>&) {
    return Transcript{"", tr("editor.voice.not_built")};
  };
}

#endif

}  // namespace redgem::voice
