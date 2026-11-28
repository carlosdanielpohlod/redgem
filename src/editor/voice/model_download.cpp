#include "editor/voice/model_download.hpp"

#include <chrono>
#include <fstream>
#include <system_error>
#include <utility>

#include "core/translations.hpp"

namespace redgem::voice {
namespace {

bool finished(const std::future<std::optional<std::string>>& future) {
  return future.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

}  // namespace

ModelDownload::ModelDownload(SpeechModel model, std::filesystem::path folder, std::unique_ptr<ChunkFetcher> fetcher)
    : model_(std::move(model)), folder_(std::move(folder)), fetcher_(std::move(fetcher)) {
  std::error_code fs_error;
  std::filesystem::create_directories(folder_, fs_error);
  if (fs_error) {
    fail(folder_.u8string() + ": " + fs_error.message());
    return;
  }
  have_ = downloaded_bytes(folder_, model_);
  request_next();
}

// (A checksum still being computed is waited for: its thread reads the file.)
ModelDownload::~ModelDownload() {
  if (checksum_.valid()) checksum_.wait();
}

void ModelDownload::request_next() {
  asked_ = next_range(have_, model_.bytes);
  if (!asked_) return verify();
  std::string error;
  if (!fetcher_->fetch(model_.url, *asked_, error)) fail(error);
}

void ModelDownload::poll() {
  if (state_ == DownloadState::Verifying) return finish_verifying();
  if (state_ != DownloadState::Fetching) return;
  if (auto chunk = fetcher_->poll()) take(*chunk);
}

void ModelDownload::take(const FetchedChunk& chunk) {
  if (!asked_) return;
  std::string problem = chunk_problem(chunk, *asked_, model_.bytes);
  if (!problem.empty()) return fail(tr("editor.voice.download_failed", {{"error", problem}}));
  if (!append(chunk.bytes)) return;
  have_ += chunk.bytes.size();
  request_next();
}

bool ModelDownload::append(const std::string& bytes) {
  const std::filesystem::path part = partial_file(folder_, model_);
  std::ofstream out(part, std::ios::binary | std::ios::app);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  out.close();
  if (!out) fail(tr("editor.voice.cannot_write", {{"file", part.u8string()}}));
  return static_cast<bool>(out);
}

void ModelDownload::verify() {
  state_ = DownloadState::Verifying;
  checksum_ = std::async(std::launch::async, file_sha256, partial_file(folder_, model_));
}

// Once the checksum is known: the file takes the model's name, or goes when it is not the model.
void ModelDownload::finish_verifying() {
  if (!finished(checksum_)) return;
  const std::optional<std::string> checksum = checksum_.get();
  const std::filesystem::path part = partial_file(folder_, model_);
  std::error_code fs_error;
  if (checksum != model_.sha256) {
    std::filesystem::remove(part, fs_error);
    return fail(tr("editor.voice.checksum_mismatch"));
  }
  std::filesystem::rename(part, model_file(folder_, model_), fs_error);
  if (fs_error) return fail(part.u8string() + ": " + fs_error.message());
  state_ = DownloadState::Done;
}

void ModelDownload::fail(std::string why) {
  state_ = DownloadState::Failed;
  error_ = std::move(why);
}

}  // namespace redgem::voice
