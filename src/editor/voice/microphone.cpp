#include "editor/voice/microphone.hpp"

// miniaudio's header, read with the options raylib's audio module compiles miniaudio with
// (raylib's src/raudio.c): its device must have the same layout here as in the library that
// holds its code. RedgemMiniaudioDeviceBytes checks that it does.
#define MA_NO_JACK
#define MA_NO_WAV
#define MA_NO_FLAC
#define MA_NO_MP3
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <utility>
#include <vector>

#include "audio/raylib_mixdown.h"
#include "core/translations.hpp"

namespace redgem::voice {
namespace {

constexpr std::size_t kMostSamples = static_cast<std::size_t>(kLongestRecording * kSampleRate);
constexpr ma_uint32 kMono = 1;

// A capture device of the default microphone, in the format speech is turned into text from.
ma_device_config capture_config(ma_device_data_proc heard, void* user) {
  ma_device_config config = ma_device_config_init(ma_device_type_capture);
  config.capture.format = ma_format_f32;
  config.capture.channels = kMono;
  config.sampleRate = static_cast<ma_uint32>(kSampleRate);
  config.dataCallback = heard;
  config.pUserData = user;
  return config;
}

class Microphone final : public Recorder {
 public:
  Microphone() : samples_(kMostSamples) {}
  ~Microphone() override { close(); }
  Microphone(const Microphone&) = delete;
  Microphone& operator=(const Microphone&) = delete;

  bool start(std::string& error) override {
    if (!microphone_layout_matches()) return refuse(tr("editor.voice.audio_mismatch"), error);
    count_ = 0;
    const ma_device_config config = capture_config(&Microphone::heard, this);
    if (ma_device_init(nullptr, &config, &device_) != MA_SUCCESS)
      return refuse(tr("editor.voice.no_microphone"), error);
    open_ = true;
    if (ma_device_start(&device_) == MA_SUCCESS) return true;
    close();
    return refuse(tr("editor.voice.microphone_refused"), error);
  }

  std::vector<float> stop() override {
    close();
    return {samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(count_.load())};
  }

  std::size_t recorded() const override { return count_.load(); }

 private:
  static bool refuse(const std::string& why, std::string& error) {
    error = why;
    return false;
  }

  // (On miniaudio's own thread: the device is stopped, and that thread joined, before close returns.)
  static void heard(ma_device* device, void* /*output*/, const void* input, ma_uint32 frames) {
    auto* self = static_cast<Microphone*>(device->pUserData);
    const std::size_t at = self->count_.load();
    const std::size_t taken = std::min<std::size_t>(frames, self->samples_.size() - at);
    std::memcpy(self->samples_.data() + at, input, taken * sizeof(float));
    self->count_.store(at + taken);
  }

  void close() {
    if (std::exchange(open_, false)) ma_device_uninit(&device_);
  }

  ma_device device_;  // (filled in by ma_device_init)
  bool open_ = false;
  std::vector<float> samples_;  // (written by miniaudio's thread up to count_, read once it stopped)
  std::atomic<std::size_t> count_{0};
};

}  // namespace

std::unique_ptr<Recorder> microphone() { return std::make_unique<Microphone>(); }

bool microphone_layout_matches() {
  return RedgemMiniaudioDeviceBytes() == sizeof(ma_device) + sizeof(ma_device_config);
}

}  // namespace redgem::voice
