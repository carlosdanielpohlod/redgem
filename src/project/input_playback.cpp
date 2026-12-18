#include "project/input_playback.hpp"

namespace redgem::tools {

// What the last event held for its frame only is let go of the frame after it.
void InputPlayback::end_pulses(ScriptedInputSource& source) {
  if (pulsing_) end_run_pulses(source, events_[next_ - 1]);
  pulsing_ = false;
}

void InputPlayback::advance(ScriptedInputSource& source, RunScreen screen) {
  end_pulses(source);
  if (due()) {
    apply_run_input(source, events_[next_++], screen, plugged_);
    pulsing_ = true;
  }
  ++frame_;
}

}  // namespace redgem::tools
