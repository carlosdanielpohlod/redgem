#pragma once

// A Transcriber that runs a speech engine on a thread of its own, so that the editor's frames go
// on while speech is turned into text.

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "editor/voice/dictation.hpp"

namespace redgem::voice {

// Turns `audio` into text in `language`; gives up early once `stop` is true (its text then goes
// unread). Called on the transcriber's thread, one call at a time.
using SpeechEngine = std::function<Transcript(const std::vector<float>& audio, const std::string& language,
                                              const std::atomic<bool>& stop)>;

std::unique_ptr<Transcriber> threaded_transcriber(SpeechEngine engine);

}  // namespace redgem::voice
