// The real speech model on a short recording (tests/fixtures/voice/ask_not.wav: a few seconds of a
// speech in the public domain, 16 kHz mono). Opt-in: it runs only when REDGEM_VOICE_MODEL names a
// whisper model on this machine (one the Agent panel downloaded, say), and the editor was built with
// speech to text. Nothing is downloaded by a test.
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/platform.hpp"
#include "editor/voice/dictation.hpp"
#include "editor/voice/whisper_engine.hpp"

using namespace redgem;

namespace {

constexpr const char* kModelVariable = "REDGEM_VOICE_MODEL";
constexpr std::size_t kWavHeaderBytes = 12;   // "RIFF", its size, "WAVE"
constexpr std::size_t kChunkHeaderBytes = 8;  // a chunk's name and size
constexpr float kSampleScale = 32768.0f;      // 16-bit samples as floats in [-1, 1]

std::uint32_t little_endian(const std::string& bytes, std::size_t at) {
  std::uint32_t value = 0;
  std::memcpy(&value, bytes.data() + at, sizeof(value));
  return value;
}

// The 16-bit samples of a WAV file's data chunk, as floats.
std::vector<float> wav_samples(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  std::size_t at = kWavHeaderBytes;
  while (at + kChunkHeaderBytes <= bytes.size() && bytes.compare(at, 4, "data") != 0) {
    at += kChunkHeaderBytes + little_endian(bytes, at + 4);
  }
  REQUIRE(at + kChunkHeaderBytes <= bytes.size());
  const std::size_t count = little_endian(bytes, at + 4) / sizeof(std::int16_t);
  std::vector<float> samples(count);
  for (std::size_t i = 0; i < count; ++i) {
    std::int16_t sample = 0;
    std::memcpy(&sample, bytes.data() + at + kChunkHeaderBytes + i * sizeof(sample), sizeof(sample));
    samples[i] = static_cast<float>(sample) / kSampleScale;
  }
  return samples;
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

}  // namespace

TEST_CASE("the speech model turns a short recording into its words (opt-in)") {
  const std::filesystem::path model = platform::environment_path(kModelVariable);
  if (model.empty() || !voice::speech_built_in()) {
    MESSAGE("skipped: set REDGEM_VOICE_MODEL to a whisper model file to run it");
    return;
  }
  REQUIRE(std::filesystem::exists(model));
  const std::vector<float> audio = wav_samples(std::filesystem::path(REDGEM_FIXTURES_DIR) / "voice" / "ask_not.wav");
  const std::atomic<bool> stop{false};
  const voice::Transcript transcript = voice::whisper_engine(model)(audio, "auto", stop);
  CHECK(transcript.error.empty());
  const std::string text = lower(voice::clean_transcript(transcript.text));
  MESSAGE("heard: " << text);
  CHECK(text.find("ask not") != std::string::npos);
  CHECK(text.find("country") != std::string::npos);
}
