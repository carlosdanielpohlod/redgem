#pragma once

// `redgem run --profile`: the run's frames timed and its scripts sampled, as Debug.profiling = true
// does in a game (see core/frame_profiler.hpp and script/script_sampler.hpp), then said in a few
// lines after the run:
//
//   profile of the last 120 frames: 812.4 steps a second with no window
//     frame 1.23 ms on average, 3.40 ms at most
//     update 0.80 ms on average, 2.10 ms at most
//   scripts: 523 samples over the whole run; the methods most often running their own code:
//     Enemy#update 41.5% self, 52.0% total
//
// A run has no window: what it times is the game's own work (scripts, physics, the scene), as
// fast as the machine plays it, never drawing or waiting for the screen.

#include <cstddef>
#include <string>

namespace redgem {
class Engine;
}  // namespace redgem

namespace redgem::tools {

// The script methods a profile lists, most self samples first.
inline constexpr std::size_t kProfiledMethodsShown = 10;

// Starts timing the frames, and with it sampling the scripts, before the run's first frame.
void start_run_profile(Engine& engine);
// What the profile found, once the run ended.
std::string run_profile_text(Engine& engine);

}  // namespace redgem::tools
