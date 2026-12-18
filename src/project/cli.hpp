#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "app/recording.hpp"
#include "app/window_presenter.hpp"
#include "project/game_templates.hpp"

namespace redgem {

enum class RunMode { Editor, Game, NewGame, BuildGame, Help, Version };

// How the command line asks for a video (see RecordOptions).
inline constexpr const char* kRecordOption = "--record";
inline constexpr const char* kRecordFpsOption = "--record-fps";
inline constexpr const char* kRecordSizeOption = "--record-size";
inline constexpr const char* kRecordScaleOption = "--record-scale";
inline constexpr const char* kRecordSecondsOption = "--record-seconds";
inline constexpr const char* kRecordAudioOption = "--record-audio";

struct CliOptions {
  RunMode mode = RunMode::Editor;
  std::filesystem::path game_dir;
  std::string template_name = kDefaultTemplate;  // RunMode::NewGame
  std::filesystem::path build_dir;               // RunMode::BuildGame
  std::string build_target;        // --target linux|windows|macos|android (empty: the system this runs on)
  bool android_bundle = false;     // --bundle: an Android build makes an App Bundle (.aab), not an APK
  bool loose = false;              // --loose: a build keeps the game's files loose, not packed into game.rgpak
  std::optional<std::string> gpu;  // --gpu auto|dedicated|integrated (overrides the saved setting)
  // --record <file> plays the game into a video (with --record-fps, --record-size, --record-scale,
  // --record-seconds and --record-audio); no file: nothing is recorded.
  RecordOptions record;
  // --scene <name>: the scene playing starts on (with --play or --record); none: the game's first.
  std::optional<std::string> scene;
  // --input <plan.json>: planned input the game reads in place of the devices (with --play or --record).
  std::optional<std::filesystem::path> input;
  bool editor_bridge = false;  // --editor-bridge: opt-in authenticated local tooling
  // --editor-bridge-address <address>: the bridge, listening there (tools::bridge_address_allowed)
  std::string editor_bridge_address;
  // --ruby-eval (development builds only): the bridge, answering game_eval too (project/ruby_eval.hpp)
  bool ruby_eval = false;
};

struct CliResult {
  bool ok = false;
  std::string error;
  CliOptions options;
};

CliResult parse_cli(const std::vector<std::string>& args);
// What is wrong with the folder a line opens in the editor or plays: it is not there, most likely a
// mistyped command ("redgem bulid"). Empty when nothing is, or the line names no folder. (Apart from
// parse_cli, which reads the line alone.)
std::string missing_game_folder(const CliOptions& options);
// The window a game is played in from the command line (--play): the developer's way to play,
// so it comes with what a developer watches (the frames-per-second counter).
GameWindowOptions developer_play_options(const CliOptions& options, GpuChoice gpu = GpuChoice::Auto);
// The same window for a game played from planned input (--input), which comes out the same every
// time: it draws the same random numbers, starts with nothing saved (its data goes in `data`, an
// empty folder that outlives the run) and leaves the pointer to the person at the machine.
GameWindowOptions planned_play_options(GameWindowOptions window, const std::filesystem::path& data);
std::string usage();
// What --version says: "RedGem" and the version the program was built as.
std::string version_line();

}  // namespace redgem
