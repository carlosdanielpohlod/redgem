#pragma once

// The speech models voice input can use, and what decides whether one is downloaded. A model is
// never shipped with the editor (it is large): the Agent panel offers to download it the first
// time voice input is used, into the user's RedGem data folder, and checks it against the SHA-256
// pinned here before using it.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace redgem::voice {

// One model file: where it comes from (a pinned revision, so its bytes never change), how large it
// is and its SHA-256, in lower-case hexadecimal digits.
struct SpeechModel {
  std::string id;    // what the settings call it ("small")
  std::string file;  // its file's name, in the models folder
  std::string url;
  std::uint64_t bytes = 0;
  std::string sha256;
};

// The models there are, the default first.
const std::vector<SpeechModel>& speech_models();
// The model `id` names; the default when it names none.
const SpeechModel& model_named(const std::string& id, const std::vector<SpeechModel>& models);

// Where voice input keeps its models: "voice-models" in the user's RedGem data folder.
std::filesystem::path models_folder();
// The model's file in `folder`, and the file its download is written to until it is checked.
std::filesystem::path model_file(const std::filesystem::path& folder, const SpeechModel& model);
std::filesystem::path partial_file(const std::filesystem::path& folder, const SpeechModel& model);

enum class ModelState {
  Missing,  // not downloaded (or only part of it)
  Present,  // downloaded and checked: its file has the model's size
};
// Whether the model is in `folder`. (Its checksum is checked once, as it is downloaded: the file
// only gets its name once it matched.)
ModelState model_state(const std::filesystem::path& folder, const SpeechModel& model);
// How many bytes of the model's download are already in `folder` (a download stopped halfway goes
// on from there).
std::uint64_t downloaded_bytes(const std::filesystem::path& folder, const SpeechModel& model);
// Deletes the model and any part of its download. False, with `error`, when a file stays.
bool remove_model(const std::filesystem::path& folder, const SpeechModel& model, std::string& error);

// The SHA-256 of a file's bytes, in lower-case hexadecimal digits; nullopt when it cannot be read.
std::optional<std::string> file_sha256(const std::filesystem::path& file);
// The same, of bytes in memory.
std::string bytes_sha256(const std::string& bytes);

// What happens when the user asks for voice input.
enum class ModelStep {
  Ready,     // the model is there: recording starts
  AskFirst,  // it is not: the panel asks before downloading anything (it says how large it is)
  Download,  // it is not, and the user said yes
};
ModelStep model_step(ModelState state, bool user_agreed);

// A part of the model's file, from `first` to `last` (both included, as HTTP's Range counts).
struct ByteRange {
  std::uint64_t first = 0;
  std::uint64_t last = 0;
  std::uint64_t size() const { return last - first + 1; }
};
// The model is fetched a part at a time, each small enough for one web request's answer.
// (2 MiB: a part arrives within a request's longest timeout, 120 s, down to 18 KB/s.)
inline constexpr std::uint64_t kChunkBytes = 2ULL * 1024 * 1024;
// The next part to fetch once `have` bytes of `total` are in; nullopt once they all are.
std::optional<ByteRange> next_range(std::uint64_t have, std::uint64_t total);
// The Range header that asks for it ("bytes=0-4194303").
std::string range_header(const ByteRange& range);

// What one part's answer came to.
struct FetchedChunk {
  int status = 0;             // the HTTP status; 0 when no answer came
  std::string content_range;  // its Content-Range header
  std::string bytes;
  std::string error;  // why no answer came
};
// Why an answer is not the part asked for of a file of `total` bytes (a 206 whose Content-Range
// and length are that part's); empty when it is.
std::string chunk_problem(const FetchedChunk& chunk, const ByteRange& range, std::uint64_t total);

// A size as people read it: "181 MB".
std::string size_text(std::uint64_t bytes);

}  // namespace redgem::voice
