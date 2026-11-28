#include "project/mcp_record_tool.hpp"

#include <chrono>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/encoder_process.hpp"
#include "app/recording.hpp"
#include "core/files.hpp"
#include "core/platform.hpp"
#include "project/cli.hpp"
#include "project/game_templates.hpp"
#include "project/tool_play.hpp"

namespace redgem::tools::mcp {
namespace {

namespace fs = std::filesystem;

constexpr const char* kSaidFile = "recording-said.txt";
// The end of what the recording said, when it failed: enough for its errors, not a log.
constexpr std::size_t kMostSaidBytes = 4096;
constexpr const char* kSoundOn = "on";
constexpr const char* kSoundOff = "off";

fs::path game_folder(const Options& options) { return fs::weakly_canonical(fs::absolute(options.game)); }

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
  const std::string text = args.value("size", std::string(kDefaultRecordingSize));
  const auto size = frame_size_from(text);
  if (!size || !fits_a_screen(*size)) throw std::invalid_argument("size must be WIDTHxHEIGHT, at most 3840x2160");
  return text;
}

// This program, on the game, recording into `file` for as long as asked.
std::vector<std::string> record_words(const Options& options, const Json& args, const fs::path& file) {
  return {platform::executable_path().string(),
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
}

// The last of what it said: where its errors are.
std::string said_end(const fs::path& said) {
  std::string error;
  const std::string text = read_text_file(said, error).value_or("");
  if (text.size() <= kMostSaidBytes) return text;
  return "..." + text.substr(text.size() - kMostSaidBytes);
}

bool recorded(const ProcessEnd& end, const fs::path& file) {
  std::error_code fs_error;
  return end.exited && end.code == 0 && fs::is_regular_file(file, fs_error);
}

std::string size_of(const fs::path& file) {
  std::error_code fs_error;
  return std::to_string(fs::file_size(file, fs_error)) + " bytes";
}

// What a recording stopped past its limit says: the game hung, and what of the video is there.
std::string hung_text(const fs::path& file, std::chrono::milliseconds limit) {
  const std::string seconds = std::to_string(std::chrono::duration_cast<std::chrono::seconds>(limit).count());
  std::string text = "the game hung: the recording did not end within " + seconds + " s, and was stopped";
  std::error_code fs_error;
  if (fs::is_regular_file(file, fs_error))
    text += "; what it wrote is kept in " + file.u8string() + " (" + size_of(file) + ")";
  return text + "\n";
}

Json outcome(const ProcessEnd& end, const fs::path& file, const fs::path& said, std::chrono::milliseconds limit) {
  if (end.timed_out) return tool_result(hung_text(file, limit) + said_end(said), true);
  if (recorded(end, file)) return tool_result("recorded " + file.u8string() + " (" + size_of(file) + ")");
  const std::string how = end.started ? "the recording failed" : "the recording could not start";
  return tool_result(how + " (it needs a display and ffmpeg on the PATH):\n" + said_end(said), true);
}

// How long a recording of `seconds` may take.
std::chrono::milliseconds recording_limit(double seconds) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(seconds)) +
         kRecordingGrace;
}

}  // namespace

Json run_recording(const std::vector<std::string>& words, const fs::path& file, std::chrono::milliseconds limit) {
  std::error_code fs_error;
  fs::create_directories(file.parent_path(), fs_error);
  const ScratchFolder scratch;
  const fs::path said = scratch.path() / kSaidFile;
  return outcome(run_within(words, said, limit), file, said, limit);
}

Json game_record(const Options& options, const Json& args) {
  const fs::path file = video_file(options, args);
  const std::vector<std::string> words = record_words(options, args, file);  // (checked before anything changes)
  std::error_code fs_error;
  if (fs::exists(file, fs_error) && !args.value("confirm", false))
    throw std::invalid_argument(file.filename().string() + " is there already: confirm=true replaces it");
  fs::remove(file, fs_error);  // (so that a recording that fails is not taken for the one before)
  return run_recording(words, file, recording_limit(args.value("seconds", kDefaultRecordingSeconds)));
}

}  // namespace redgem::tools::mcp
