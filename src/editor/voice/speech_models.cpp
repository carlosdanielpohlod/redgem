#include "editor/voice/speech_models.hpp"

#include <mbedtls/sha256.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>

#include "core/platform.hpp"

namespace redgem::voice {
namespace {

constexpr const char* kModelsFolderName = "voice-models";
constexpr const char* kPartialSuffix = ".part";
constexpr int kPartialContent = 206;  // HTTP's answer with part of a file
constexpr std::size_t kDigestBytes = 32;
constexpr std::size_t kReadBytes = 1024 * 1024;  // a file is hashed this much at a time
constexpr int kHexDigitsPerByte = 2;
constexpr double kBytesPerMegabyte = 1000.0 * 1000.0;
constexpr double kRoundingHalf = 0.5;
constexpr int kSha256 = 0;  // (mbedtls_sha256_starts: 0 is SHA-256, 1 SHA-224)

// The whisper.cpp models on Hugging Face, at one revision of their repository.
constexpr const char* kModelsAt =
    "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/";

std::string hexadecimal(const std::array<unsigned char, kDigestBytes>& digest) {
  std::ostringstream text;
  text << std::hex << std::setfill('0');
  for (const unsigned char byte : digest) text << std::setw(kHexDigitsPerByte) << static_cast<unsigned int>(byte);
  return text.str();
}

// A SHA-256 over bytes given a piece at a time.
class Sha256 {
 public:
  Sha256() {
    mbedtls_sha256_init(&context_);
    mbedtls_sha256_starts(&context_, kSha256);
  }
  ~Sha256() { mbedtls_sha256_free(&context_); }
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;

  void add(const char* bytes, std::size_t count) {
    mbedtls_sha256_update(&context_, reinterpret_cast<const unsigned char*>(bytes), count);
  }
  std::string finish() {
    std::array<unsigned char, kDigestBytes> digest{};
    mbedtls_sha256_finish(&context_, digest.data());
    return hexadecimal(digest);
  }

 private:
  mbedtls_sha256_context context_;
};

std::uint64_t file_size_or_zero(const std::filesystem::path& file) {
  std::error_code error;
  const std::uintmax_t size = std::filesystem::file_size(file, error);
  return error ? 0 : static_cast<std::uint64_t>(size);
}

bool remove_file(const std::filesystem::path& file, std::string& error) {
  std::error_code fs_error;
  std::filesystem::remove(file, fs_error);
  if (fs_error) error = file.u8string() + ": " + fs_error.message();
  return !fs_error;
}

// "bytes 0-1023/59707625" as its numbers.
struct ContentRange {
  std::uint64_t first = 0;
  std::uint64_t last = 0;
  std::uint64_t total = 0;
};

// Reads a number at `at`, then the `after` character (none at the end of the text); false when
// they are not there.
bool read_number(const std::string& text, std::size_t& at, std::uint64_t& number, char after) {
  const char* end = text.data() + text.size();
  const auto [stop, error] = std::from_chars(text.data() + at, end, number);
  if (error != std::errc()) return false;
  at = static_cast<std::size_t>(stop - text.data());
  if (after == '\0') return stop == end;
  if (stop == end || *stop != after) return false;
  ++at;
  return true;
}

std::optional<ContentRange> read_content_range(const std::string& text) {
  constexpr const char* kUnit = "bytes ";
  if (text.rfind(kUnit, 0) != 0) return std::nullopt;
  ContentRange range;
  std::size_t at = std::strlen(kUnit);
  const bool read = read_number(text, at, range.first, '-') && read_number(text, at, range.last, '/') &&
                    read_number(text, at, range.total, '\0');
  if (!read) return std::nullopt;
  return range;
}

bool same_range(const ContentRange& answered, const ByteRange& asked, std::uint64_t total) {
  return answered.first == asked.first && answered.last == asked.last && answered.total == total;
}

}  // namespace

const std::vector<SpeechModel>& speech_models() {
  // Whisper "small" and "base", multilingual, quantized to 5 bits (q5_1): small understands
  // Portuguese and English far better than base, and is still quick on a laptop's processor.
  static const std::vector<SpeechModel> models = {
      {"small", "ggml-small-q5_1.bin", std::string(kModelsAt) + "ggml-small-q5_1.bin", 190085487,
       "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb"},
      {"base", "ggml-base-q5_1.bin", std::string(kModelsAt) + "ggml-base-q5_1.bin", 59707625,
       "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898"},
  };
  return models;
}

const SpeechModel& model_named(const std::string& id, const std::vector<SpeechModel>& models) {
  const auto found =
      std::find_if(models.begin(), models.end(), [&id](const SpeechModel& model) { return model.id == id; });
  return found == models.end() ? models.front() : *found;
}

std::filesystem::path models_folder() { return platform::user_data_dir() / kModelsFolderName; }

std::filesystem::path model_file(const std::filesystem::path& folder, const SpeechModel& model) {
  return folder / std::filesystem::u8path(model.file);
}

std::filesystem::path partial_file(const std::filesystem::path& folder, const SpeechModel& model) {
  return folder / std::filesystem::u8path(model.file + kPartialSuffix);
}

ModelState model_state(const std::filesystem::path& folder, const SpeechModel& model) {
  return file_size_or_zero(model_file(folder, model)) == model.bytes ? ModelState::Present : ModelState::Missing;
}

std::uint64_t downloaded_bytes(const std::filesystem::path& folder, const SpeechModel& model) {
  return std::min(file_size_or_zero(partial_file(folder, model)), model.bytes);
}

bool remove_model(const std::filesystem::path& folder, const SpeechModel& model, std::string& error) {
  return remove_file(model_file(folder, model), error) && remove_file(partial_file(folder, model), error);
}

std::optional<std::string> file_sha256(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return std::nullopt;
  Sha256 hash;
  std::vector<char> buffer(kReadBytes);
  while (in) {
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    hash.add(buffer.data(), static_cast<std::size_t>(in.gcount()));
  }
  if (in.bad()) return std::nullopt;
  return hash.finish();
}

std::string bytes_sha256(const std::string& bytes) {
  Sha256 hash;
  hash.add(bytes.data(), bytes.size());
  return hash.finish();
}

ModelStep model_step(ModelState state, bool user_agreed) {
  if (state == ModelState::Present) return ModelStep::Ready;
  return user_agreed ? ModelStep::Download : ModelStep::AskFirst;
}

std::optional<ByteRange> next_range(std::uint64_t have, std::uint64_t total) {
  if (have >= total) return std::nullopt;
  return ByteRange{have, std::min(have + kChunkBytes, total) - 1};
}

std::string range_header(const ByteRange& range) {
  return "bytes=" + std::to_string(range.first) + "-" + std::to_string(range.last);
}

std::string chunk_problem(const FetchedChunk& chunk, const ByteRange& range, std::uint64_t total) {
  if (!chunk.error.empty()) return chunk.error;
  if (chunk.status != kPartialContent) return "the server answered " + std::to_string(chunk.status);
  const auto answered = read_content_range(chunk.content_range);
  if (!answered || !same_range(*answered, range, total)) return "the server sent another part of the file";
  if (chunk.bytes.size() != range.size()) return "the server sent a part of the wrong length";
  return "";
}

std::string size_text(std::uint64_t bytes) {
  return std::to_string(static_cast<long long>(static_cast<double>(bytes) / kBytesPerMegabyte + kRoundingHalf)) + " MB";
}

}  // namespace redgem::voice
