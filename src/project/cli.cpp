#include "project/cli.hpp"

#include <algorithm>
#include <iterator>
#include <system_error>

#include "core/command_line.hpp"
#include "core/config.hpp"
#include "core/files.hpp"
#include "core/translations.hpp"
#include "project/cli_reading.hpp"
#include "project/run_plan.hpp"
#include "project/game_templates.hpp"

namespace redgem {

namespace cli {

void fail(Reading& reading, const std::string& message) {
  reading.result.ok = false;
  reading.result.error = message;
  reading.done = true;
}

void choose(Reading& reading, RunMode mode) {
  CliOptions& options = reading.result.options;
  reading.conflict = reading.conflict || (reading.mode_chosen && options.mode != mode);
  options.mode = mode;
  reading.mode_chosen = true;
}

}  // namespace cli

namespace {

using cli::Reading;

// The subcommands.
constexpr const char* kNewCommand = "new";
constexpr const char* kBuildCommand = "build";

// What --version says before the version.
constexpr const char* kProgramName = "RedGem";

// What goes between the names of the templates in the usage.
constexpr const char* kTemplateSeparator = "|";

struct Command {
  const char* word;
  RunMode mode;
};
constexpr Command kCommands[] = {{kNewCommand, RunMode::NewGame}, {kBuildCommand, RunMode::BuildGame}};

// A subcommand is the first word of the line, or it is not there.
void read_command(Reading& reading) {
  if (reading.args.empty()) return;
  const auto* command = std::find_if(std::begin(kCommands), std::end(kCommands),
                                     [&reading](const Command& known) { return reading.args.front() == known.word; });
  if (command == std::end(kCommands)) return;
  cli::choose(reading, command->mode);
  reading.next = 1;
}

bool needs_game(RunMode mode) {
  return mode == RunMode::Game || mode == RunMode::NewGame || mode == RunMode::BuildGame;
}

bool lacks_game(const CliOptions& options) { return needs_game(options.mode) && options.game_dir.empty(); }

// Whether a build was asked for and the folder to build into was not given yet.
bool lacks_out_dir(const CliOptions& options) {
  return options.mode == RunMode::BuildGame && options.build_dir.empty();
}

// Where an argument that is no option goes: the game's folder, then (for a build) the folder to
// build into. nullptr when the line has no place for it.
std::filesystem::path* place_for_folder(CliOptions& options) {
  if (options.game_dir.empty()) return &options.game_dir;
  if (lacks_out_dir(options)) return &options.build_dir;
  return nullptr;
}

void read_folder(Reading& reading, const std::string& arg) {
  std::filesystem::path* place = place_for_folder(reading.result.options);
  if (place == nullptr) {
    cli::fail(reading, tr("project.cli.unexpected_argument", {{"argument", arg}}));
    return;
  }
  *place = normalized_folder(arg);
}

void read_argument(Reading& reading) {
  const std::string& arg = reading.args[reading.next++];
  if (const cli::Option* option = cli::find_option(arg)) {
    option->read(reading);
  } else if (command_line::is_option(arg)) {
    cli::fail(reading, tr("project.cli.unknown_option", {{"option", arg}}));
  } else {
    read_folder(reading, arg);
  }
}

// Whether --bundle was given to anything but a build (nothing else makes an app).
bool bundle_outside_build(const CliOptions& options) {
  return options.android_bundle && options.mode != RunMode::BuildGame;
}

// Whether --loose was given to anything but a build (nothing else ships the game's files).
bool loose_outside_build(const CliOptions& options) { return options.loose && options.mode != RunMode::BuildGame; }

// Whether --scene was given to anything but playing (nothing else starts on a scene).
bool scene_outside_play(const CliOptions& options) { return options.scene && options.mode != RunMode::Game; }

// Whether --input was given to anything but playing (nothing else reads the game's input).
bool input_outside_play(const CliOptions& options) { return options.input && options.mode != RunMode::Game; }

// What is wrong with the mode and folders a line chose; empty when nothing is.
std::string mode_problem(const Reading& reading) {
  const CliOptions& options = reading.result.options;
  if (reading.conflict) return tr("project.cli.choose_one_mode");
  if (lacks_game(options)) return tr("project.cli.missing_game_dir");
  if (lacks_out_dir(options)) return tr("project.cli.missing_out_dir");
  return {};
}

// What is wrong with the options a line gave its mode; empty when nothing is.
std::string option_problem(const CliOptions& options) {
  if (bundle_outside_build(options)) return tr("project.cli.bundle_needs_build");
  if (loose_outside_build(options)) return tr("project.cli.loose_needs_build");
  if (scene_outside_play(options)) return tr("project.cli.scene_needs_play");
  if (input_outside_play(options)) return tr("project.cli.input_needs_play");
  return {};
}

// What is wrong with a line that was read to its end; empty when nothing is.
std::string problem_with(const Reading& reading) {
  const std::string problem = mode_problem(reading);
  return problem.empty() ? option_problem(reading.result.options) : problem;
}

// Whether the line opens a folder it names in the editor, or plays it.
bool opens_named_folder(const CliOptions& options) {
  const bool opens = options.mode == RunMode::Editor || options.mode == RunMode::Game;
  return opens && !options.game_dir.empty();
}

}  // namespace

// Whether the folder is surely not there. (One that cannot be looked at is left to the editor or
// the game, which say why they cannot open it.)
bool surely_missing(const std::filesystem::path& folder) {
  std::error_code fs_error;
  return !std::filesystem::exists(folder, fs_error) && !fs_error;
}

std::string missing_game_folder(const CliOptions& options) {
  if (!opens_named_folder(options)) return {};
  if (!surely_missing(options.game_dir)) return {};
  return tr("project.cli.no_game_folder", {{"game_dir", options.game_dir.string()}});
}

std::string usage() {
  return tr("project.cli.usage", {{"templates", template_names(kTemplateSeparator)},
                                  {"scene_file", config::kSceneFileName},
                                  {"scripts_dir", config::kScriptsDirName}});
}

std::string version_line() { return std::string(kProgramName) + " " + REDGEM_VERSION; }

GameWindowOptions developer_play_options(const CliOptions& options, GpuChoice gpu) {
  GameWindowOptions window;
  window.game_dir = options.game_dir;
  window.show_fps = true;
  window.gpu = gpu;
  window.scene_name = options.scene.value_or(config::kMainSceneName);
  window.capture_cursor = true;
  if (!options.record.file.empty()) window.record = options.record;
  return window;
}

GameWindowOptions planned_play_options(GameWindowOptions window, const std::filesystem::path& data) {
  window.capture_cursor = false;
  window.repeat_seed = tools::RunPlan{}.seed;  // (the one `redgem run` starts from)
  window.data_folder = data;
  return window;
}

CliResult parse_cli(const std::vector<std::string>& args) {
  Reading reading(args);
  read_command(reading);
  while (reading.more()) read_argument(reading);
  if (reading.done) return reading.result;
  reading.result.error = problem_with(reading);
  reading.result.ok = reading.result.error.empty();
  return reading.result;
}

}  // namespace redgem
