#pragma once

// Dictation in the Agent panel: the microphone records while the user speaks, then the speech is
// turned into text on a thread of its own, and the text goes into the message box (never sent by
// itself). The audio stays in memory: it is never written to a file, nor sent anywhere.

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace redgem::voice {

// The audio speech is turned into text from: mono, 16 000 samples a second, as floats in [-1, 1].
inline constexpr int kSampleRate = 16000;
// A recording stops by itself after this long (and is turned into text): a minute of speech is a
// long message, and the time it takes to turn into text grows with it.
inline constexpr double kLongestRecording = 60.0;
// Shorter than this is no speech (a click of the button and another): nothing is turned into text.
inline constexpr double kShortestRecording = 0.3;
// The shortcut held at least this long stops the recording as it is let go (push to talk); a tap
// leaves it recording, until the next press.
inline constexpr double kHoldToTalk = 0.4;

// What hears the user: the microphone, or a test's fake.
class Recorder {
 public:
  virtual ~Recorder() = default;
  // Opens the microphone and starts recording. False, with `error`, when it cannot (no microphone,
  // or the system did not let the editor use it).
  virtual bool start(std::string& error) = 0;
  // Stops, and gives what was recorded.
  virtual std::vector<float> stop() = 0;
  // How many samples were recorded so far.
  virtual std::size_t recorded() const = 0;
};

// What a recording came to: its text, or why there is none.
struct Transcript {
  std::string text;
  std::string error;
};

// What turns speech into text without the editor waiting: the speech model on a thread, or a
// test's fake.
class Transcriber {
 public:
  virtual ~Transcriber() = default;
  // Starts turning `audio` into text, in `language` ("auto", or a language's code such as "pt").
  virtual void start(std::vector<float> audio, const std::string& language) = 0;
  // The text, once it is ready.
  virtual std::optional<Transcript> poll() = 0;
  // Drops the text being made (stops making it when it can).
  virtual void cancel() = 0;
};

enum class DictationState { Idle, Recording, Transcribing };

// What dictation is doing, and what moves it from one state to the next. Times are in seconds,
// on any clock that goes on (the editor's).
class Dictation {
 public:
  Dictation(std::unique_ptr<Recorder> recorder, std::unique_ptr<Transcriber> transcriber);

  // The microphone button, or the shortcut, pressed: recording starts, or stops when it was on.
  void press(double now);
  // The shortcut let go: a recording it started by being held stops.
  void release(double now);
  // Escape: the recording, or the text being made of it, is dropped.
  void cancel();
  // Once a frame: a recording too long stops by itself; the text, once it is made.
  std::optional<std::string> poll(double now);

  DictationState state() const { return state_; }
  // How long the recording has lasted.
  double elapsed(double now) const;
  // Why the last recording gave no text (empty when it did, or none was made).
  const std::string& error() const { return error_; }
  void set_language(std::string language) { language_ = std::move(language); }

 private:
  void start(double now);
  void stop();
  std::optional<std::string> take(const Transcript& transcript);

  std::unique_ptr<Recorder> recorder_;
  std::unique_ptr<Transcriber> transcriber_;
  DictationState state_ = DictationState::Idle;
  double started_ = 0.0;
  bool pressed_to_start_ = false;  // the press that started the recording is still held
  std::string language_ = "auto";
  std::string error_;
};

// Whether audio holds anything but silence: a microphone the system keeps from the editor (on
// the Mac, until the user allows it) records zeros.
bool heard_something(const std::vector<float>& audio);
// The model's text as it goes into the box: its pieces joined, with no surrounding spaces, and
// without its notes of what is not speech ("[BLANK_AUDIO]", "(music)").
std::string clean_transcript(const std::string& text);
// A recording's length as the panel shows it: "0:07", "1:00".
std::string clock_text(double seconds);

}  // namespace redgem::voice
