#include "editor/voice/dictation.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

#include "core/translations.hpp"

namespace redgem::voice {
namespace {

// A sample this quiet or quieter is silence (a microphone that hears a room is never this still).
constexpr float kSilence = 1.0e-4f;
constexpr int kSecondsPerMinute = 60;
constexpr std::size_t kClockTextBytes = 16;

// Where the note starting at `open` ends, or npos when its bracket is not closed.
std::size_t note_end(const std::string& text, std::size_t open) {
  const char close = text[open] == '[' ? ']' : ')';
  return text.find(close, open);
}

std::string without_notes(const std::string& text) {
  std::string kept;
  std::size_t at = 0;
  while (at < text.size()) {
    const std::size_t open = text.find_first_of("[(", at);
    const std::size_t end = open == std::string::npos ? std::string::npos : note_end(text, open);
    if (end == std::string::npos) return kept + text.substr(at);
    kept += text.substr(at, open - at) + ' ';
    at = end + 1;
  }
  return kept;
}

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// Every run of spaces and line breaks as one space, none at the ends.
std::string collapsed(const std::string& text) {
  std::string kept;
  for (const char c : text) {
    if (!is_space(c)) {
      kept += c;
    } else if (!kept.empty() && kept.back() != ' ') {
      kept += ' ';
    }
  }
  if (!kept.empty() && kept.back() == ' ') kept.pop_back();
  return kept;
}

// Too little was recorded to hold speech.
bool too_short(const std::vector<float>& audio) {
  return static_cast<double>(audio.size()) < kShortestRecording * kSampleRate;
}

}  // namespace

Dictation::Dictation(std::unique_ptr<Recorder> recorder, std::unique_ptr<Transcriber> transcriber)
    : recorder_(std::move(recorder)), transcriber_(std::move(transcriber)) {}

void Dictation::press(double now) {
  if (state_ == DictationState::Recording) return stop();
  if (state_ != DictationState::Idle) return;
  start(now);
  pressed_to_start_ = state_ == DictationState::Recording;
}

void Dictation::release(double now) {
  if (state_ != DictationState::Recording || !std::exchange(pressed_to_start_, false)) return;
  if (elapsed(now) >= kHoldToTalk) stop();
}

void Dictation::start(double now) {
  error_.clear();
  if (!recorder_->start(error_)) return;
  state_ = DictationState::Recording;
  started_ = now;
}

void Dictation::stop() {
  std::vector<float> audio = recorder_->stop();
  state_ = DictationState::Idle;
  pressed_to_start_ = false;
  if (too_short(audio)) return;
  if (!heard_something(audio)) {
    error_ = tr("editor.voice.silent");
    return;
  }
  transcriber_->start(std::move(audio), language_);
  state_ = DictationState::Transcribing;
}

void Dictation::cancel() {
  if (state_ == DictationState::Recording) recorder_->stop();
  if (state_ == DictationState::Transcribing) transcriber_->cancel();
  state_ = DictationState::Idle;
  pressed_to_start_ = false;
  error_.clear();
}

std::optional<std::string> Dictation::poll(double now) {
  if (state_ == DictationState::Recording && elapsed(now) >= kLongestRecording) stop();
  if (state_ != DictationState::Transcribing) return std::nullopt;
  const std::optional<Transcript> transcript = transcriber_->poll();
  if (!transcript) return std::nullopt;
  state_ = DictationState::Idle;
  return take(*transcript);
}

std::optional<std::string> Dictation::take(const Transcript& transcript) {
  if (!transcript.error.empty()) {
    error_ = transcript.error;
    return std::nullopt;
  }
  std::string text = clean_transcript(transcript.text);
  if (text.empty()) error_ = tr("editor.voice.no_speech");
  if (text.empty()) return std::nullopt;
  return text;
}

double Dictation::elapsed(double now) const { return state_ == DictationState::Recording ? now - started_ : 0.0; }

bool heard_something(const std::vector<float>& audio) {
  return std::any_of(audio.begin(), audio.end(), [](float sample) { return std::fabs(sample) > kSilence; });
}

std::string clean_transcript(const std::string& text) { return collapsed(without_notes(text)); }

std::string clock_text(double seconds) {
  const int whole = static_cast<int>(std::max(seconds, 0.0));
  char text[kClockTextBytes];
  std::snprintf(text, sizeof(text), "%d:%02d", whole / kSecondsPerMinute, whole % kSecondsPerMinute);
  return text;
}

}  // namespace redgem::voice
