#pragma once

// MCP's game_record tool: the saved game played into a video, as `redgem <game> --record` does
// (app/recording.hpp): this program started again on the game, in a window of its own, each frame
// a fixed step, and the video made by ffmpeg. The video goes next to the game, into
// <game>-recordings/<name>.mp4; one already there is replaced only with confirm. `scene` names
// the scene it starts on, as in game_run and game_shot; without it, the scene the game starts on.

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "core/clock.hpp"
#include "project/mcp_tools.hpp"

namespace redgem::tools::mcp {

inline constexpr const char* kRecordingsSuffix = "-recordings";
inline constexpr const char* kVideoExtension = ".mp4";
inline constexpr const char* kDefaultRecordingName = "recording";
inline constexpr double kDefaultRecordingSeconds = 5.0;
inline constexpr const char* kDefaultRecordingSize = "1280x720";
// The largest picture a recording is drawn at: a 4K screen.
inline constexpr int kMostRecordingWidth = 3840;
inline constexpr int kMostRecordingHeight = 2160;
// How long a recording may take past the time its frames take (starting the game, loading its
// scene, the encoder finishing the video): past it, the game is taken for hung and stopped.
inline constexpr std::chrono::seconds kRecordingGrace{20};
// The most a frame of kAllowancePixels may take, drawn, read back and encoded, on a slow machine:
// a bigger frame is allowed more, in proportion. A recording is allowed its own length at least.
inline constexpr std::chrono::milliseconds kFrameAllowance{100};
inline constexpr double kAllowancePixels = 1920.0 * 1080.0;
// What a recording writes until it is done, next to the video: "trailer.partial.mp4". A finished
// one replaces the video; a hung one is left there, as far as it got.
inline constexpr const char* kPartialSuffix = ".partial";

Json game_record(const Options& options, const Json& args);

// The video a recording is made in until it is done.
std::filesystem::path partial_file(const std::filesystem::path& video);

// Runs a recording (`words`, the program first) that writes partial_file(video), for at most
// `limit`: what game_record answers. A finished one replaces `video`; one past its limit is
// stopped, and what it wrote is left in the partial file. The limit is kept on `clock` (see
// run_within).
Json run_recording(const std::vector<std::string>& words, const std::filesystem::path& video,
                   std::chrono::milliseconds limit, Clock& clock = steady_clock());

}  // namespace redgem::tools::mcp
