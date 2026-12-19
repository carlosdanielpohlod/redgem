// Voice input in the Agent panel, with a fake microphone, a fake speech engine and a fake web: no
// microphone, no model and no network are used. The recording's states, where dictated text goes in
// the message box, the pinned models and their checksums, and when a model is downloaded.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "editor/voice/dictation.hpp"
#include "editor/voice/microphone.hpp"
#include "editor/voice/model_download.hpp"
#include "editor/voice/speech_models.hpp"
#include "editor/voice/text_insert.hpp"
#include "editor/voice/threaded_transcriber.hpp"
#include "editor/voice/voice_input.hpp"
#include "editor/voice/voice_settings.hpp"
#include "temp_dirs.hpp"

using namespace redgem::voice;
namespace fs = std::filesystem;

namespace {

constexpr float kSpeech = 0.25f;  // a sample of something heard
constexpr double kSecond = 1.0;
constexpr int kStatusPartial = 206;
constexpr int kStatusOk = 200;
constexpr std::size_t kTwoChunksAndABit = 2 * kChunkBytes + 1234;
constexpr int kMostPolls = 1000;  // a bound for a fake that never answers, never a measure
// The longest a test waits for another thread (the speech engine's, a checksum's) before it fails:
// a bound, never a measure.
constexpr std::chrono::seconds kThreadPatience{30};

std::vector<float> speech(double seconds) {
  return std::vector<float>(static_cast<std::size_t>(seconds * kSampleRate), kSpeech);
}

// What the fake microphone does, kept by the test once the microphone is handed over.
struct MicScript {
  bool refuses = false;
  std::vector<float> audio = speech(2.0);
  int starts = 0;
  int stops = 0;
};

class FakeMicrophone final : public Recorder {
 public:
  explicit FakeMicrophone(std::shared_ptr<MicScript> script) : script_(std::move(script)) {}
  bool start(std::string& error) override {
    ++script_->starts;
    if (script_->refuses) error = "no microphone";
    return !script_->refuses;
  }
  std::vector<float> stop() override {
    ++script_->stops;
    return script_->audio;
  }
  std::size_t recorded() const override { return script_->audio.size(); }

 private:
  std::shared_ptr<MicScript> script_;
};

struct EngineScript {
  std::vector<float> heard;
  std::string language;
  std::optional<Transcript> answer = Transcript{" Hello there. ", ""};
  int starts = 0;
  bool cancelled = false;
};

class FakeTranscriber final : public Transcriber {
 public:
  explicit FakeTranscriber(std::shared_ptr<EngineScript> script) : script_(std::move(script)) {}
  void start(std::vector<float> audio, const std::string& language) override {
    ++script_->starts;
    script_->heard = std::move(audio);
    script_->language = language;
  }
  std::optional<Transcript> poll() override { return std::exchange(script_->answer, std::nullopt); }
  void cancel() override { script_->cancelled = true; }

 private:
  std::shared_ptr<EngineScript> script_;
};

// A file served a part at a time, as a web server answers a Range request.
struct ServedFile {
  std::string bytes;
  int requests = 0;
  std::uint64_t first_asked = 0;
  bool fails = false;
};

class FakeFetcher final : public ChunkFetcher {
 public:
  explicit FakeFetcher(std::shared_ptr<ServedFile> file) : file_(std::move(file)) {}
  bool fetch(const std::string& /*url*/, const ByteRange& range, std::string& /*error*/) override {
    if (file_->requests++ == 0) file_->first_asked = range.first;
    asked_ = range;
    return true;
  }
  std::optional<FetchedChunk> poll() override {
    if (!asked_) return std::nullopt;
    const ByteRange range = *std::exchange(asked_, std::nullopt);
    if (file_->fails) return FetchedChunk{0, "", "", "the connection broke"};
    const std::string total = std::to_string(file_->bytes.size());
    const std::string content_range =
        "bytes " + std::to_string(range.first) + "-" + std::to_string(range.last) + "/" + total;
    return FetchedChunk{kStatusPartial, content_range, file_->bytes.substr(range.first, range.size()), ""};
  }

 private:
  std::shared_ptr<ServedFile> file_;
  std::optional<ByteRange> asked_;
};

std::string pattern_bytes(std::size_t size) {
  std::string bytes(size, '\0');
  for (std::size_t i = 0; i < size; ++i) bytes[i] = static_cast<char>('a' + i % 26);
  return bytes;
}

SpeechModel model_of(const std::string& bytes) {
  return {"tiny", "tiny.bin", "https://example.com/tiny.bin", bytes.size(), bytes_sha256(bytes)};
}

void write_file(const fs::path& file, const std::string& bytes) {
  std::ofstream out(file, std::ios::binary);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string read_file(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Polls a download until it ends. The fake web answers at once, so its parts come in a bounded
// number of polls; the checksum is computed on a thread of its own, which ends however busy the
// computer is, so it is waited for (not timed).
void run_download(ModelDownload& download) {
  for (int i = 0; i < kMostPolls && download.state() == DownloadState::Fetching; ++i) download.poll();
  const auto give_up = std::chrono::steady_clock::now() + kThreadPatience;
  while (download.state() == DownloadState::Verifying && std::chrono::steady_clock::now() < give_up) {
    std::this_thread::yield();
    download.poll();
  }
}

struct Fakes {
  std::shared_ptr<MicScript> mic = std::make_shared<MicScript>();
  std::shared_ptr<EngineScript> engine = std::make_shared<EngineScript>();
};

Dictation dictation(const Fakes& fakes) {
  return Dictation(std::make_unique<FakeMicrophone>(fakes.mic), std::make_unique<FakeTranscriber>(fakes.engine));
}

}  // namespace

TEST_CASE("a press records, another press stops and the speech becomes text") {
  Fakes fakes;
  Dictation voice = dictation(fakes);
  voice.set_language("pt");
  voice.press(0.0);
  voice.release(0.0);
  CHECK(voice.state() == DictationState::Recording);
  CHECK(voice.elapsed(1.5) == doctest::Approx(1.5));
  voice.press(2.0);
  CHECK(voice.state() == DictationState::Transcribing);
  CHECK(fakes.engine->heard.size() == fakes.mic->audio.size());
  CHECK(fakes.engine->language == "pt");
  CHECK(voice.poll(2.1) == std::optional<std::string>("Hello there."));
  CHECK(voice.state() == DictationState::Idle);
}

TEST_CASE("the shortcut held talks until it is let go; a tap records until the next press") {
  Fakes fakes;
  Dictation held = dictation(fakes);
  held.press(0.0);
  held.release(kHoldToTalk + kSecond);
  CHECK(held.state() == DictationState::Transcribing);

  Dictation tapped = dictation(fakes);
  tapped.press(0.0);
  tapped.release(kHoldToTalk / 2.0);
  CHECK(tapped.state() == DictationState::Recording);
  tapped.release(kSecond * 3.0);  // (no press held any more: nothing changes)
  CHECK(tapped.state() == DictationState::Recording);
  tapped.press(kSecond * 4.0);
  CHECK(tapped.state() == DictationState::Transcribing);
}

TEST_CASE("a recording too short, or silent, is not turned into text") {
  Fakes fakes;
  fakes.mic->audio = speech(kShortestRecording / 2.0);
  Dictation voice = dictation(fakes);
  voice.press(0.0);
  voice.press(kSecond);
  CHECK(voice.state() == DictationState::Idle);
  CHECK(voice.error().empty());

  fakes.mic->audio.assign(kSampleRate * 2, 0.0f);
  voice.press(2.0);
  voice.press(4.0);
  CHECK(voice.state() == DictationState::Idle);
  CHECK_FALSE(voice.error().empty());
  CHECK(fakes.engine->starts == 0);
}

TEST_CASE("no microphone: dictation does not start and says why") {
  Fakes fakes;
  fakes.mic->refuses = true;
  Dictation voice = dictation(fakes);
  voice.press(0.0);
  CHECK(voice.state() == DictationState::Idle);
  CHECK(voice.error() == "no microphone");
}

TEST_CASE("Escape drops the recording, or the text being made of it") {
  Fakes fakes;
  Dictation voice = dictation(fakes);
  voice.press(0.0);
  voice.cancel();
  CHECK(voice.state() == DictationState::Idle);
  CHECK(fakes.mic->stops == 1);
  CHECK(fakes.engine->starts == 0);

  voice.press(1.0);
  voice.press(3.0);
  voice.cancel();
  CHECK(voice.state() == DictationState::Idle);
  CHECK(fakes.engine->cancelled);
}

TEST_CASE("a recording stops by itself at its longest") {
  Fakes fakes;
  Dictation voice = dictation(fakes);
  voice.press(0.0);
  CHECK_FALSE(voice.poll(kLongestRecording - kSecond));
  CHECK(voice.state() == DictationState::Recording);
  voice.poll(kLongestRecording);
  CHECK(voice.state() != DictationState::Recording);
  CHECK(fakes.engine->starts == 1);
}

TEST_CASE("the engine's error, or text with no speech, is said") {
  Fakes fakes;
  fakes.engine->answer = Transcript{"", "the model broke"};
  Dictation failing = dictation(fakes);
  failing.press(0.0);
  failing.press(2.0);
  CHECK_FALSE(failing.poll(2.1));
  CHECK(failing.error() == "the model broke");

  fakes.engine->answer = Transcript{" [BLANK_AUDIO]", ""};
  Dictation silent = dictation(fakes);
  silent.press(0.0);
  silent.press(2.0);
  CHECK_FALSE(silent.poll(2.1));
  CHECK_FALSE(silent.error().empty());
}

TEST_CASE("the model's text is cleaned before it goes into the box") {
  CHECK(clean_transcript(" [BLANK_AUDIO]") == "");
  CHECK(clean_transcript(" Hello  world.\n And more.") == "Hello world. And more.");
  CHECK(clean_transcript(" (música) Olá, tudo bem?") == "Olá, tudo bem?");
  CHECK(clean_transcript("an open [bracket") == "an open [bracket");
  CHECK(clock_text(7.9) == "0:07");
  CHECK(clock_text(60.0) == "1:00");
  CHECK(clock_text(-1.0) == "0:00");
}

TEST_CASE("dictated words go in at the cursor, spaced from the words around them") {
  CHECK(insert_at("", 0, "hello").text == "hello");
  const Inserted middle = insert_at("ask what", 3, "not");
  CHECK(middle.text == "ask not what");
  CHECK(middle.cursor == 7);
  CHECK(insert_at("ask ", 4, "not").text == "ask not");
  CHECK(insert_at("end", std::string::npos, "more").text == "end more");
  CHECK(insert_at("end", std::string::npos, "more").cursor == 8);
  CHECK(insert_at("word", 0, "first").text == "first word");
  CHECK(insert_at("x", 1, "").text == "x");
  // "ação": the cursor inside the two bytes of "ç" is taken back to where the letter starts.
  const std::string word = "a\xc3\xa7\xc3\xa3o";
  CHECK(insert_at(word, 2, "z").text == "a z \xc3\xa7\xc3\xa3o");
}

TEST_CASE("the models are pinned: a revision, a size and a SHA-256 each") {
  const auto& models = speech_models();
  REQUIRE(models.size() >= 2);
  CHECK(models.front().id == "small");
  for (const SpeechModel& model : models) {
    CHECK(model.sha256.size() == 64);
    CHECK(model.bytes > 0);
    CHECK(model.url.find("/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/") != std::string::npos);
    CHECK(model.url.rfind("https://", 0) == 0);
  }
  CHECK(model_named("base", models).id == "base");
  CHECK(model_named("gone", models).id == "small");
  CHECK(model_named("", models).id == "small");
  CHECK(size_text(190085487) == "190 MB");
}

TEST_CASE("SHA-256 of bytes and of a file") {
  CHECK(bytes_sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  const auto dir = redgem::test::unique_temp_dir("voice_sha");
  const std::string bytes = pattern_bytes(kChunkBytes + 7);
  write_file(dir / "file.bin", bytes);
  CHECK(file_sha256(dir / "file.bin") == bytes_sha256(bytes));
  CHECK_FALSE(file_sha256(dir / "missing.bin"));
}

TEST_CASE("a model is downloaded only once the user agreed") {
  CHECK(model_step(ModelState::Present, false) == ModelStep::Ready);
  CHECK(model_step(ModelState::Present, true) == ModelStep::Ready);
  CHECK(model_step(ModelState::Missing, false) == ModelStep::AskFirst);
  CHECK(model_step(ModelState::Missing, true) == ModelStep::Download);
}

TEST_CASE("a model is fetched a part at a time, and each answer must be the part asked for") {
  const auto first = next_range(0, kTwoChunksAndABit);
  REQUIRE(first);
  CHECK(first->first == 0);
  CHECK(first->size() == kChunkBytes);
  const auto last = next_range(2 * kChunkBytes, kTwoChunksAndABit);
  REQUIRE(last);
  CHECK(last->last == kTwoChunksAndABit - 1);
  CHECK_FALSE(next_range(kTwoChunksAndABit, kTwoChunksAndABit));
  CHECK(range_header({0, 1023}) == "bytes=0-1023");

  const ByteRange range{0, 9};
  CHECK(chunk_problem({kStatusPartial, "bytes 0-9/20", std::string(10, 'x'), ""}, range, 20).empty());
  CHECK_FALSE(chunk_problem({kStatusOk, "", std::string(20, 'x'), ""}, range, 20).empty());
  CHECK_FALSE(chunk_problem({kStatusPartial, "bytes 10-19/20", std::string(10, 'x'), ""}, range, 20).empty());
  CHECK_FALSE(chunk_problem({kStatusPartial, "bytes 0-9/21", std::string(10, 'x'), ""}, range, 20).empty());
  CHECK_FALSE(chunk_problem({kStatusPartial, "bytes 0-9/20", std::string(9, 'x'), ""}, range, 20).empty());
  CHECK(chunk_problem({0, "", "", "timed out"}, range, 20) == "timed out");
}

TEST_CASE("a download is checked against its SHA-256 before the model takes its name") {
  const auto dir = redgem::test::unique_temp_dir("voice_download");
  auto served = std::make_shared<ServedFile>();
  served->bytes = pattern_bytes(kTwoChunksAndABit);
  const SpeechModel model = model_of(served->bytes);
  CHECK(model_state(dir, model) == ModelState::Missing);
  ModelDownload download(model, dir, std::make_unique<FakeFetcher>(served));
  run_download(download);
  CHECK(download.state() == DownloadState::Done);
  CHECK(served->requests == 3);
  CHECK(model_state(dir, model) == ModelState::Present);
  CHECK(read_file(model_file(dir, model)) == served->bytes);
  CHECK_FALSE(fs::exists(partial_file(dir, model)));
}

TEST_CASE("a download whose checksum is wrong is deleted") {
  const auto dir = redgem::test::unique_temp_dir("voice_corrupt");
  auto served = std::make_shared<ServedFile>();
  served->bytes = pattern_bytes(kChunkBytes / 2);
  SpeechModel model = model_of(served->bytes);
  model.sha256 = bytes_sha256("something else");
  ModelDownload download(model, dir, std::make_unique<FakeFetcher>(served));
  run_download(download);
  CHECK(download.state() == DownloadState::Failed);
  CHECK_FALSE(download.error().empty());
  CHECK_FALSE(fs::exists(partial_file(dir, model)));
  CHECK(model_state(dir, model) == ModelState::Missing);
}

TEST_CASE("a download stopped halfway goes on from where it was; a broken one keeps what came") {
  const auto dir = redgem::test::unique_temp_dir("voice_resume");
  auto served = std::make_shared<ServedFile>();
  served->bytes = pattern_bytes(kTwoChunksAndABit);
  const SpeechModel model = model_of(served->bytes);
  write_file(partial_file(dir, model), served->bytes.substr(0, kChunkBytes));
  CHECK(downloaded_bytes(dir, model) == kChunkBytes);

  served->fails = true;
  ModelDownload broken(model, dir, std::make_unique<FakeFetcher>(served));
  broken.poll();
  CHECK(broken.state() == DownloadState::Failed);
  CHECK(broken.error().find("the connection broke") != std::string::npos);
  CHECK(served->first_asked == kChunkBytes);
  CHECK(downloaded_bytes(dir, model) == kChunkBytes);

  served->fails = false;
  served->requests = 0;
  ModelDownload resumed(model, dir, std::make_unique<FakeFetcher>(served));
  run_download(resumed);
  CHECK(resumed.state() == DownloadState::Done);
  CHECK(served->first_asked == kChunkBytes);
  CHECK(served->requests == 2);
  CHECK(read_file(model_file(dir, model)) == served->bytes);
}

TEST_CASE("voice input asks before downloading its model, then dictates") {
  const auto dir = redgem::test::unique_temp_dir("voice_input");
  Fakes fakes;
  auto served = std::make_shared<ServedFile>();
  served->bytes = pattern_bytes(kChunkBytes / 4);
  VoiceSetup setup;
  setup.settings_file = dir / "voice.json";
  setup.models_folder = dir / "models";
  setup.models = {model_of(served->bytes)};
  setup.recorder = [&fakes] { return std::make_unique<FakeMicrophone>(fakes.mic); };
  setup.transcriber = [&fakes](const fs::path&) { return std::make_unique<FakeTranscriber>(fakes.engine); };
  setup.fetcher = [served] { return std::make_unique<FakeFetcher>(served); };
  VoiceInput voice(setup);

  voice.press(0.0);
  CHECK(voice.step() == VoiceStep::Offering);
  CHECK(served->requests == 0);
  voice.decline_download();
  CHECK(voice.step() == VoiceStep::Idle);
  voice.press(1.0);
  voice.accept_download();
  CHECK(voice.step() == VoiceStep::Downloading);
  // (The fake web answers at once; the checksum's thread ends however busy the computer is.)
  const auto give_up = std::chrono::steady_clock::now() + kThreadPatience;
  while (voice.step() == VoiceStep::Downloading && std::chrono::steady_clock::now() < give_up) {
    std::this_thread::yield();
    voice.poll(1.0);
  }
  REQUIRE(voice.model_present());
  CHECK(voice.error().empty());

  voice.press(2.0);
  voice.release(2.0);
  CHECK(voice.step() == VoiceStep::Recording);
  voice.press(4.0);
  CHECK(voice.step() == VoiceStep::Transcribing);
  CHECK(voice.poll(4.1) == std::optional<std::string>("Hello there."));
  CHECK(fakes.engine->language == kAutoLanguage);

  std::string error;
  CHECK(voice.remove_model(setup.models.front(), error));
  CHECK_FALSE(voice.model_present());
  CHECK_FALSE(fs::exists(model_file(setup.models_folder, setup.models.front())));
}

TEST_CASE("a model file changed on disk after its download is offered again, not used") {
  const auto dir = redgem::test::unique_temp_dir("voice_changed");
  Fakes fakes;
  auto served = std::make_shared<ServedFile>();
  served->bytes = pattern_bytes(kChunkBytes / 4);
  VoiceSetup setup;
  setup.settings_file = dir / "voice.json";
  setup.models_folder = dir / "models";
  setup.models = {model_of(served->bytes)};
  setup.recorder = [&fakes] { return std::make_unique<FakeMicrophone>(fakes.mic); };
  setup.transcriber = [&fakes](const fs::path&) { return std::make_unique<FakeTranscriber>(fakes.engine); };
  setup.fetcher = [served] { return std::make_unique<FakeFetcher>(served); };
  fs::create_directories(setup.models_folder);
  write_file(model_file(setup.models_folder, setup.models.front()),
             std::string(served->bytes.size(), 'x'));  // the right size, another file
  VoiceInput voice(setup);
  REQUIRE(voice.model_present());  // by its size alone, until it is used

  voice.press(0.0);
  CHECK(voice.step() == VoiceStep::Offering);
  CHECK_FALSE(voice.error().empty());
  CHECK(fakes.mic->starts == 0);  // nothing was recorded with it
  voice.accept_download();
  const auto give_up = std::chrono::steady_clock::now() + kThreadPatience;
  while (voice.step() == VoiceStep::Downloading && std::chrono::steady_clock::now() < give_up) {
    std::this_thread::yield();
    voice.poll(0.0);
  }
  REQUIRE(voice.model_present());
  CHECK(read_file(model_file(setup.models_folder, setup.models.front())) == served->bytes);
  voice.press(1.0);
  voice.release(1.0);
  CHECK(voice.step() == VoiceStep::Recording);
}

TEST_CASE("voice settings are kept, and a language not offered is not read") {
  const auto dir = redgem::test::unique_temp_dir("voice_settings");
  const fs::path file = dir / "voice.json";
  CHECK(read_voice_settings(file).language == kAutoLanguage);
  std::string error;
  REQUIRE(write_voice_settings(file, {"pt", "base"}, error));
  CHECK(read_voice_settings(file).language == "pt");
  CHECK(read_voice_settings(file).model == "base");
  REQUIRE(write_voice_settings(file, {"klingon", ""}, error));
  CHECK(read_voice_settings(file).language == kAutoLanguage);
}

namespace {

// A speech engine each of whose calls waits until the test lets it end: what it was given, as
// "language:samples". The test waits for each call to begin, so nothing is timed. (Each call is
// let go before the next one is waited for: a wait that fails leaves no call held.)
class HeldEngine {
 public:
  // (The engine's thread may outlive the test's last look at it: it holds the engine too.)
  static SpeechEngine speech(const std::shared_ptr<HeldEngine>& engine) {
    return [engine](const std::vector<float>& audio, const std::string& language, const std::atomic<bool>& stop) {
      return engine->run(audio, language, stop);
    };
  }

  // Whether the call numbered `call` (from 1) began.
  bool began(int call) {
    std::unique_lock<std::mutex> hold(lock_);
    return changed_.wait_for(hold, kThreadPatience, [&] { return began_ >= call; });
  }

  void let_go(int call) {
    const std::lock_guard<std::mutex> hold(lock_);
    let_go_ = call;
    changed_.notify_all();
  }

  // For each call, whether it had been told to stop when it was let go.
  std::vector<bool> told_to_stop() {
    const std::lock_guard<std::mutex> hold(lock_);
    return told_to_stop_;
  }

  Transcript run(const std::vector<float>& audio, const std::string& language, const std::atomic<bool>& stop) {
    std::unique_lock<std::mutex> hold(lock_);
    const int call = ++began_;
    changed_.notify_all();
    changed_.wait(hold, [&] { return let_go_ >= call; });
    told_to_stop_.push_back(stop.load());
    return Transcript{language + ":" + std::to_string(audio.size()), ""};
  }

 private:
  std::mutex lock_;
  std::condition_variable changed_;
  int began_ = 0;   // (under lock_) calls begun
  int let_go_ = 0;  // (under lock_) the calls up to this one may end
  std::vector<bool> told_to_stop_;
};

// Polls until a text comes: the engine's thread gives it however busy the computer is (empty when
// none came within kThreadPatience).
std::string next_text(Transcriber& transcriber) {
  const auto give_up = std::chrono::steady_clock::now() + kThreadPatience;
  while (std::chrono::steady_clock::now() < give_up) {
    if (std::optional<Transcript> text = transcriber.poll()) return text->text;
    std::this_thread::yield();
  }
  return {};
}

}  // namespace

TEST_CASE("the speech engine runs on a thread of its own; a dropped text is never given") {
  auto engine = std::make_shared<HeldEngine>();
  auto transcriber = threaded_transcriber(HeldEngine::speech(engine));
  transcriber->start(std::vector<float>(3, kSpeech), "en");
  REQUIRE(engine->began(1));
  CHECK_FALSE(transcriber->poll());  // the engine is still at it
  engine->let_go(1);
  CHECK(next_text(*transcriber) == "en:3");

  // Dropped while the engine is at it: it is told to stop, and its text is never given. (Calls are
  // made one at a time: once the next began, the dropped one's text was dealt with.)
  transcriber->start(std::vector<float>(1, kSpeech), "pt");
  REQUIRE(engine->began(2));
  transcriber->cancel();
  engine->let_go(2);
  transcriber->start(std::vector<float>(2, kSpeech), "en");
  REQUIRE(engine->began(3));
  CHECK_FALSE(transcriber->poll());
  engine->let_go(3);
  CHECK(next_text(*transcriber) == "en:2");
  CHECK(engine->told_to_stop() == std::vector<bool>{false, true, false});

  // A call still running (one that never looks at its stop flag) never makes start, cancel or the
  // end wait: each returns while the engine is held.
  transcriber->start(std::vector<float>(1, kSpeech), "en");
  REQUIRE(engine->began(4));
  transcriber->cancel();
  transcriber->start(std::vector<float>(4, kSpeech), "en");
  CHECK_FALSE(transcriber->poll());
  engine->let_go(4);
  REQUIRE(engine->began(5));
  engine->let_go(5);
  CHECK(next_text(*transcriber) == "en:4");
  transcriber->start(std::vector<float>(1, kSpeech), "en");
  REQUIRE(engine->began(6));
  transcriber.reset();
  engine->let_go(6);  // (its thread then ends by itself)
}

TEST_CASE("the microphone reads miniaudio's device as raylib's audio module does") {
  CHECK(microphone_layout_matches());
}
