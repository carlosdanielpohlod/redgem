#pragma once

// MCP's game_record tool: the saved game played into a video, as `redgem <game> --record` does
// (app/recording.hpp): this program started again on the game, in a window of its own, each frame
// a fixed step, and the video made by ffmpeg. The video goes next to the game, into
// <game>-recordings/<name>.mp4; one already there is replaced only with confirm.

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

Json game_record(const Options& options, const Json& args);

}  // namespace redgem::tools::mcp
