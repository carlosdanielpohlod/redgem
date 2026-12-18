#include "project/mcp_record_tool.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/encoder_process.hpp"
#include "app/recording.hpp"
#include "core/files.hpp"
#include "core/platform.hpp"
#include "project/cli.hpp"
#include "project/game_templates.hpp"
#include "project/scene_command.hpp"
#include "project/tool_play.hpp"

namespace redgem::tools::mcp {
namespace {

namespace fs = std::filesystem;

constexpr const char* kSaidFile = "recording-said.txt";
// The end of what the recording said, when it failed: enough for its errors, not a log.
constexpr std::size_t kMostSaidBytes = 4096;

// <game>-recordings/<name>.mp4, next to the game.
fs::path video_file(const Options& options, const Json& args) {
  const std::string name = args.value("name", std::string(kDefaultRecordingName));
  if (!valid_game_name(name)) throw std::invalid_argument("name must be letters, digits, spaces, - and _");
  const fs::path game = game_folder(options);
  return game.parent_path() / (game.filename().string() + kRecordingsSuffix) / (name + kVideoExtension);
}

bool fits_a_screen(const FrameSize& size) {
  return size.width <= kMostRecordingWidth && size.height <= kMostRecordingHeight;
}

std::string size_text(const Json& args) {
  std::string text = args.value("size", std::string(kDefaultRecordingSize));
  const auto size = frame_size_from(text);
  if (!size || !fits_a_screen(*size)) throw std::invalid_argument("size must be WIDTHxHEIGHT, at most 3840x2160");
  return text;
}

// The scene the recording starts on, when the call names one: refused, with the scenes there
// are, when the game has no scene of that name (as game_run and game_shot refuse one).
void check_scene(const Options& options, const Json& args) {
  if (!args.contains("scene")) return;
  std::string error;
  if (!named_scene_file(game_folder(options), args["scene"].get<std::string>(), error))
    throw std::invalid_argument(error);
}

// This program, on the game, recording into `file` for as long as asked.
std::vector<std::string> record_words(const Options& options, const Json& args, const fs::path& file) {
  std::vector<std::string> words{platform::executable_path().string(),
                                 game_folder(options).string(),
                                 kRecordOption,
                                 file.string(),
                                 kRecordSecondsOption,
                                 Json(args.value("seconds", kDefaultRecordingSeconds)).dump(),
                                 kRecordFpsOption,
                                 std::to_string(args.value("fps", kDefaultRecordFps)),
                                 kRecordSizeOption,
                                 size_text(args),
                                 kRecordAudioOption,
                                 args.value("audio", false) ? kSoundOn : kSoundOff};
  if (args.contains("scene")) {
    words.emplace_back(kSceneOption);
    words.push_back(args["scene"].get<std::string>());
  }
  return words;
}

// The last of what it said: where its errors are.
std::string said_end(const fs::path& said) {
  std::string error;
  std::string text = read_text_file(said, error).value_or("");
  if (text.size() <= kMostSaidBytes) return text;
  return "..." + text.substr(text.size() - kMostSaidBytes);
}

bool recorded(const ProcessEnd& end, const fs::path& file) {
  std::error_code fs_error;
  return end.exited && end.code == 0 && fs::is_regular_file(file, fs_error);
}

std::string size_of(const fs::path& file) {
  std::error_code fs_error;
  const std::uintmax_t bytes = fs::file_size(file, fs_error);
  return fs_error ? std::string("size unknown") : std::to_string(bytes) + " bytes";
}

// What a recording stopped past its limit says: the game hung, and what of the video is there.
std::string hung_text(const fs::path& partial, std::chrono::milliseconds limit) {
  const std::string seconds = std::to_string(std::chrono::duration_cast<std::chrono::seconds>(limit).count());
  std::string text = "the game hung: the recording did not end within " + seconds + " s, and was stopped";
  std::error_code fs_error;
  if (fs::is_regular_file(partial, fs_error))
    text += "; what it wrote is kept in " + partial.u8string() + " (" + size_of(partial) + ")";
  return text + "\n";
}

// The finished video in its place, replacing an earlier one.
Json finished(const fs::path& partial, const fs::path& video) {
  std::error_code fs_error;
  fs::rename(partial, video, fs_error);
  if (fs_error)
    return tool_result(
        "recorded " + partial.u8string() + ", but it could not replace " + video.u8string() + ": " + fs_error.message(),
        true);
  return tool_result("recorded " + video.u8string() + " (" + size_of(video) + ")");
}

Json outcome(const ProcessEnd& end, const fs::path& video, const fs::path& said, std::chrono::milliseconds limit) {
  const fs::path partial = partial_file(video);
  if (end.timed_out) return tool_result(hung_text(partial, limit) + said_end(said), true);
  if (recorded(end, partial)) return finished(partial, video);
  std::error_code fs_error;
  fs::remove(partial, fs_error);  // (a failed recording leaves nothing; an earlier video stays)
  const std::string how = end.started ? "the recording failed" : "the recording could not start";
  return tool_result(how + " (it needs a display and ffmpeg on the PATH):\n" + said_end(said), true);
}

// How long its frames may take: kFrameAllowance a frame, more for bigger ones.
double frames_seconds(const Json& args, double seconds) {
  const auto size = frame_size_from(size_text(args)).value_or(FrameSize{});
  const double pixels = static_cast<double>(size.width) * static_cast<double>(size.height);
  const double frames = seconds * args.value("fps", kDefaultRecordFps);
  return frames * std::chrono::duration<double>(kFrameAllowance).count() * std::max(1.0, pixels / kAllowancePixels);
}

// How long a recording may take: what its frames may take (its own length at least), and the grace.
std::chrono::milliseconds recording_limit(const Json& args) {
  const double seconds = args.value("seconds", kDefaultRecordingSeconds);
  const std::chrono::duration<double> frames(std::max(seconds, frames_seconds(args, seconds)));
  return std::chrono::duration_cast<std::chrono::milliseconds>(frames) + kRecordingGrace;
}

}  // namespace

fs::path partial_file(const fs::path& video) {
  return video.parent_path() / (video.stem().string() + kPartialSuffix + video.extension().string());
}

Json run_recording(const std::vector<std::string>& words, const fs::path& video, std::chrono::milliseconds limit,
                   Clock& clock) {
  std::error_code fs_error;
  fs::create_directories(video.parent_path(), fs_error);
  fs::remove(partial_file(video), fs_error);  // (one an earlier hung recording left)
  const ScratchFolder scratch;
  const fs::path said = scratch.path() / kSaidFile;
  return outcome(run_within(words, said, limit, clock), video, said, limit);
}

Json game_record(const Options& options, const Json& args) {
  check_scene(options, args);
  const fs::path file = video_file(options, args);
  const std::vector<std::string> words = record_words(options, args, partial_file(file));  // (checked first)
  std::error_code fs_error;
  if (fs::exists(file, fs_error) && !args.value("confirm", false))
    throw std::invalid_argument(file.filename().string() + " is there already: confirm=true replaces it");
  return run_recording(words, file, recording_limit(args));
}

}  // namespace redgem::tools::mcp
