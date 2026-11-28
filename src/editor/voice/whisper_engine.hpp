#pragma once

// Speech to text with whisper.cpp, on the processor, offline: the audio never leaves the machine.

#include <filesystem>

#include "editor/voice/threaded_transcriber.hpp"

namespace redgem::voice {

// Whether this editor was built with speech to text (REDGEM_VOICE, on in editor builds).
bool speech_built_in();

// The engine that turns speech into text with the whisper model in `model_file`. The model is
// read the first time it is used (on the transcriber's thread), and kept for the next times.
// Without speech to text built in, its every text is an error saying so.
SpeechEngine whisper_engine(std::filesystem::path model_file);

}  // namespace redgem::voice
