#pragma once

// How smooth a run of frames was: the mean, the 99th percentile and the worst frame time, and the
// frames that stalled (took more than twice the mean), each with what most likely held it up: a
// shader compiled, a texture or a mesh sent to the graphics card, or the next scene streamed in.
// What happens in each frame is counted as it happens (count_frame_event), and taken once a frame.
// No graphics card needed here, so it can be tested.

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace redgem {

// What may hold a frame up, the likeliest first: a shader compiled; a scene streamed in (readied
// a share a frame while another is shown, or taken whole); a texture or a mesh sent to the card
// outside of that.
enum class FrameEvent { ShaderCompile, Streaming, TextureUpload, MeshUpload, Count };
inline constexpr std::size_t kFrameEventCount = static_cast<std::size_t>(FrameEvent::Count);

// How many of each happened in one frame.
using FrameEvents = std::array<int, kFrameEventCount>;

// Whether events are counted: only while something takes them each frame (a shot that moves its
// camera), else nothing is.
void collect_frame_events(bool on);
// Counts one event in the frame being drawn (on the thread that talks to the graphics card).
void count_frame_event(FrameEvent event);
// What was counted since the last call, and a fresh count for the next frame.
FrameEvents take_frame_events();

// "shader compile", "streaming", "texture upload", "mesh upload".
std::string_view frame_event_name(FrameEvent event);

// The likeliest cause among a frame's events: the first counted, in FrameEvent's order. None for a
// frame that counted nothing.
std::optional<FrameEvent> likeliest_cause(const FrameEvents& events);

// A frame of a run: its step, how long it took, and what happened in it.
struct TimedFrame {
  long long step = 0;
  double ms = 0.0;
  FrameEvents events{};
  double step_ms = 0.0;  // of `ms`, the game's step (scripts, physics) before it was drawn
};

// A frame stalls when it takes more than this many times the run's mean.
inline constexpr double kStallTimesMean = 2.0;
// The percentile told besides the mean and the worst frame.
inline constexpr double kWorstFramesShare = 0.99;

// A frame that stalled, and what likely held it up (none: nothing counted, so something else did:
// the driver, the scripts, physics, another program).
struct Stall {
  long long step = 0;
  double ms = 0.0;
  std::optional<FrameEvent> cause;
  double step_ms = 0.0;  // of `ms`, the game's step
};

struct HitchReport {
  std::size_t frames = 0;
  double mean_ms = 0.0;
  double p99_ms = 0.0;
  double max_ms = 0.0;
  std::vector<Stall> stalls;  // in the order they came
};

// The report of a run: all zero, and no stalls, for no frames. A frame's time may hold the card's
// work on the `frames_behind` frames before it (frames drawn off screen are let run a few ahead of
// the card): a stall's cause is looked for among their events too.
HitchReport hitch_report(const std::vector<TimedFrame>& frames, std::size_t frames_behind = 0);

// How many stalls each cause held up, and how many had none counted.
struct StallTally {
  std::array<int, kFrameEventCount> by_cause{};
  int unknown = 0;
};
StallTally tally_stalls(const std::vector<Stall>& stalls);

// The value under which `share` (0..1) of `values` fall (the nearest rank); 0 for none.
double percentile(std::vector<double> values, double share);

}  // namespace redgem
