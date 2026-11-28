#include "project/mcp_record_tool.hpp"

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

Json outcome(const ProcessEnd& end, const fs::path& file, const fs::path& said) {
  std::error_code fs_error;
  if (recorded(end, file))
    return tool_result("recorded " + file.u8string() + " (" + std::to_string(fs::file_size(file, fs_error)) +
                       " bytes)");
  const std::string how = end.started ? "the recording failed" : "the recording could not start";
  return tool_result(how + " (it needs a display and ffmpeg on the PATH):\n" + said_end(said), true);
}

}  // namespace

Json game_record(const Options& options, const Json& args) {
  const fs::path file = video_file(options, args);
  const std::vector<std::string> words = record_words(options, args, file);  // (checked before anything changes)
  std::error_code fs_error;
  if (fs::exists(file, fs_error) && !args.value("confirm", false))
    throw std::invalid_argument(file.filename().string() + " is there already: confirm=true replaces it");
  fs::remove(file, fs_error);  // (so that a recording that fails is not taken for the one before)
  fs::create_directories(file.parent_path(), fs_error);
  const ScratchFolder scratch;
  const fs::path said = scratch.path() / kSaidFile;
  return outcome(run_to_end(words, said), file, said);
}

}  // namespace redgem::tools::mcp
