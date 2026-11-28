#pragma once

// The default microphone, through miniaudio (the audio library inside raylib): mono, 16 kHz,
// floats, into a buffer in memory that holds kLongestRecording at most. Nothing is written to disk.

#include <memory>

#include "editor/voice/dictation.hpp"

namespace redgem::voice {

std::unique_ptr<Recorder> microphone();
// Whether this code reads miniaudio's device as raylib's audio module was compiled to (the same
// options): when not, the microphone refuses to open instead of corrupting memory.
bool microphone_layout_matches();

}  // namespace redgem::voice
