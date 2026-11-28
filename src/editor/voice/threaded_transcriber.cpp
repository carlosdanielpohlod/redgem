#include "editor/voice/threaded_transcriber.hpp"

#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "core/engine_thread.hpp"

namespace redgem::voice {
namespace {

class ThreadedTranscriber final : public Transcriber {
 public:
  explicit ThreadedTranscriber(SpeechEngine engine) : engine_(std::move(engine)) {}
  ~ThreadedTranscriber() override {
    stop_ = true;
    join();
  }
  ThreadedTranscriber(const ThreadedTranscriber&) = delete;
  ThreadedTranscriber& operator=(const ThreadedTranscriber&) = delete;

  // (A text dropped before is waited for first: the engine makes one at a time.)
  void start(std::vector<float> audio, const std::string& language) override {
    join();
    stop_ = false;
    result_.reset();
    worker_ = std::thread([this, audio = std::move(audio), language] {
      run_engine_thread([&] { finish(engine_(audio, language, stop_)); });
    });
  }

  std::optional<Transcript> poll() override {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (stop_) return std::nullopt;
    return std::exchange(result_, std::nullopt);
  }

  // (Its thread is not waited for: it stops at the engine's next look at `stop_`, and is joined
  // by the next start, or as the transcriber goes.)
  void cancel() override { stop_ = true; }

 private:
  void finish(Transcript transcript) {
    const std::lock_guard<std::mutex> lock(mutex_);
    result_ = std::move(transcript);
  }

  void join() {
    if (worker_.joinable()) worker_.join();
  }

  SpeechEngine engine_;
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::mutex mutex_;
  std::optional<Transcript> result_;  // (under mutex_)
};

}  // namespace

std::unique_ptr<Transcriber> threaded_transcriber(SpeechEngine engine) {
  return std::make_unique<ThreadedTranscriber>(std::move(engine));
}

}  // namespace redgem::voice
