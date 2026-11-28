#pragma once

// Downloading a speech model into the models folder: a part at a time (see next_range), each part
// appended to the model's ".part" file, which gets the model's name only once its SHA-256 is the
// one pinned for it. A download stopped halfway (the editor closed, the user cancelled) goes on
// from where it was the next time.

#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>

#include "editor/voice/speech_models.hpp"

namespace redgem::voice {

// What fetches one part of a file from the web, without waiting: the editor's frame goes on.
class ChunkFetcher {
 public:
  virtual ~ChunkFetcher() = default;
  // Asks for `range` of the file at `url`. False, with `error`, when the request cannot go.
  virtual bool fetch(const std::string& url, const ByteRange& range, std::string& error) = 0;
  // The answer, once it came.
  virtual std::optional<FetchedChunk> poll() = 0;
};

enum class DownloadState {
  Fetching,   // parts are on their way
  Verifying,  // all came: the file's checksum is being computed (on a thread of its own)
  Done,       // the model is in its place
  Failed,     // see error()
};

class ModelDownload {
 public:
  // Starts at once. Destroying it stops it (what came so far stays, for the next time).
  ModelDownload(SpeechModel model, std::filesystem::path folder, std::unique_ptr<ChunkFetcher> fetcher);
  ~ModelDownload();
  ModelDownload(const ModelDownload&) = delete;
  ModelDownload& operator=(const ModelDownload&) = delete;

  // Takes in what came; once a frame.
  void poll();
  DownloadState state() const { return state_; }
  std::uint64_t have() const { return have_; }
  std::uint64_t total() const { return model_.bytes; }
  const std::string& error() const { return error_; }
  const SpeechModel& model() const { return model_; }

 private:
  void request_next();
  void take(const FetchedChunk& chunk);
  bool append(const std::string& bytes);
  void verify();
  void finish_verifying();
  void fail(std::string why);

  SpeechModel model_;
  std::filesystem::path folder_;
  std::unique_ptr<ChunkFetcher> fetcher_;
  DownloadState state_ = DownloadState::Fetching;
  std::uint64_t have_ = 0;
  std::optional<ByteRange> asked_;
  std::future<std::optional<std::string>> checksum_;
  std::string error_;
};

}  // namespace redgem::voice
