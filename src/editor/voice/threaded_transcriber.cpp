#include "editor/voice/threaded_transcriber.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "core/engine_thread.hpp"

namespace redgem::voice {
namespace {

// One piece of speech to turn into text, with the flag that gives it up.
struct Job {
  std::uint64_t id = 0;
  std::vector<float> audio;
  std::string language;
  std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
};

// What the transcriber and its thread share. The thread holds it too, so the transcriber can go
// at once (the editor never waits for the engine): the thread ends by itself, after its job.
struct Shared {
  explicit Shared(SpeechEngine engine) : engine(std::move(engine)) {}

  SpeechEngine engine;
  std::mutex mutex;
  std::condition_variable wake;
  std::optional<Job> waiting;                       // (under mutex)
  std::optional<Transcript> result;                 // (under mutex) the text of job `current`
  std::uint64_t current = 0;                        // (under mutex) the job whose text is wanted
  std::shared_ptr<std::atomic<bool>> running_stop;  // (under mutex) the flag of the job running
  bool closing = false;                             // (under mutex)
};

// Waits for the next job; nullopt once the transcriber went.
std::optional<Job> next_job(Shared& shared) {
  std::unique_lock<std::mutex> lock(shared.mutex);
  shared.wake.wait(lock, [&] { return shared.closing || shared.waiting.has_value(); });
  if (shared.closing || !shared.waiting) return std::nullopt;
  Job job = std::move(*shared.waiting);
  shared.waiting.reset();
  shared.running_stop = job.stop;
  return job;
}

void finish(Shared& shared, const Job& job, Transcript transcript) {
  const std::lock_guard<std::mutex> lock(shared.mutex);
  if (job.id == shared.current && !*job.stop) shared.result = std::move(transcript);
}

void work(const std::shared_ptr<Shared>& shared) {
  while (std::optional<Job> job = next_job(*shared)) {
    finish(*shared, *job, shared->engine(job->audio, job->language, *job->stop));
  }
}

class ThreadedTranscriber final : public Transcriber {
 public:
  explicit ThreadedTranscriber(SpeechEngine engine) : shared_(std::make_shared<Shared>(std::move(engine))) {
    std::thread([shared = shared_] { run_engine_thread([&] { work(shared); }); }).detach();
  }
  ~ThreadedTranscriber() override {
    cancel();
    const std::lock_guard<std::mutex> lock(shared_->mutex);
    shared_->closing = true;
    shared_->wake.notify_all();
  }
  ThreadedTranscriber(const ThreadedTranscriber&) = delete;
  ThreadedTranscriber& operator=(const ThreadedTranscriber&) = delete;

  // (Never waits: a text dropped before is still being given up on the thread, and this one is
  // made after it.)
  void start(std::vector<float> audio, const std::string& language) override {
    const std::lock_guard<std::mutex> lock(shared_->mutex);
    Job job{++next_id_, std::move(audio), language};
    shared_->current = job.id;
    shared_->result.reset();
    shared_->waiting = std::move(job);
    shared_->wake.notify_all();
  }

  std::optional<Transcript> poll() override {
    const std::lock_guard<std::mutex> lock(shared_->mutex);
    return std::exchange(shared_->result, std::nullopt);
  }

  void cancel() override {
    const std::lock_guard<std::mutex> lock(shared_->mutex);
    shared_->current = 0;
    shared_->waiting.reset();
    shared_->result.reset();
    if (shared_->running_stop) *shared_->running_stop = true;
  }

 private:
  std::shared_ptr<Shared> shared_;
  std::uint64_t next_id_ = 0;
};

}  // namespace

std::unique_ptr<Transcriber> threaded_transcriber(SpeechEngine engine) {
  return std::make_unique<ThreadedTranscriber>(std::move(engine));
}

}  // namespace redgem::voice
