// redgem: the program games are made with. It opens the editor and the project hub and does what
// the command line asks (new, build, --play, and the tools that read, change, play and check a
// game from it: scene, run, shot, check). What players receive is another program,
// redgem-player, which a build copies next to the game's files; where games meet over the
// internet is a third, redgem-relay, and a game run on a server for players to join a fourth,
// redgem-server.

#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "app/game_texts.hpp"
#include "core/core_texts.hpp"
#include "app/user_settings.hpp"
#include "app/window_presenter.hpp"
#include "core/exit_codes.hpp"
#include "core/log.hpp"
#include "core/translations.hpp"
#include "editor/editor_texts.hpp"
#include "project/cli.hpp"
#include "project/editor_run.hpp"
#include "project/game_build.hpp"
#include "project/game_templates.hpp"
#include "project/input_playback.hpp"
#include "project/project_texts.hpp"
#include "project/run_plan.hpp"
#include "project/tool_commands.hpp"
#include "project/tool_play.hpp"
#include "project/mcp_command.hpp"
#include "project/scene_command.hpp"

namespace {

int run_editor(const redgem::CliOptions& options) {
  // (The card is chosen once, before the first window: the hub and every editor opened from it use the same.)
  return redgem::run_editor(options.game_dir, redgem::gpu_choice_for_run(options.gpu),
                            {options.editor_bridge, options.ruby_eval, options.editor_bridge_address});
}

// The game, read from the planned input of --input (refused, before any window opens, when it is no plan).
int play_planned(const redgem::CliOptions& options, const redgem::GameWindowOptions& window,
                 const std::filesystem::path& plan_file) {
  const long long frames = redgem::frames_to_record(options.record).value_or(redgem::tools::kMostSteps);
  auto plan = redgem::tools::read_input_plan(plan_file, frames);
  if (const auto* problem = std::get_if<std::string>(&plan)) {
    redgem::log::error(*problem);
    return redgem::kExitFailure;
  }
  redgem::tools::PlannedInputSource input(std::move(std::get<std::vector<redgem::tools::RunInput>>(plan)));
  const redgem::tools::ScratchFolder data;  // (gone when this ends: no take starts from another's save)
  return redgem::play_in_window(redgem::planned_play_options(window, data.path()), input);
}

int play_game(const redgem::CliOptions& options) {
  // A named scene the game lacks is refused before any window opens, with the scenes there are
  // (as `redgem run --scene` and `redgem shot --scene` refuse one).
  if (options.scene) {
    std::string error;
    if (!redgem::tools::named_scene_file(options.game_dir, *options.scene, error)) {
      redgem::log::error(error);
      return redgem::kExitFailure;
    }
  }
  const redgem::GameWindowOptions window =
      redgem::developer_play_options(options, redgem::gpu_choice_for_run(options.gpu));
  if (options.input) return play_planned(options, window, *options.input);
  return redgem::play_in_window(window);
}

int show_help(const redgem::CliOptions&) {
  std::cout << redgem::usage();
  return redgem::kExitSuccess;
}

int show_version(const redgem::CliOptions&) {
  std::cout << redgem::version_line() << "\n";
  return redgem::kExitSuccess;
}

int new_game(const redgem::CliOptions& options) {
  using namespace redgem;
  std::string error;
  if (!create_game(options.game_dir, options.template_name, error)) {
    log::error(error);
    return kExitFailure;
  }
  std::cout << tr("project.cli.created", {{"game_dir", options.game_dir.string()}, {"template", options.template_name}})
            << "\n";
  return kExitSuccess;
}

// The system a build is for: the one named on the command line (parse_cli took only names that
// exist), else the one this program runs on.
redgem::BuildTarget target_of(const redgem::CliOptions& options) {
  const auto named = redgem::build_target_from_name(options.build_target);
  return named ? *named : redgem::host_build_target();
}

// What a build made says to do with it: run it, install it on a phone, or upload it to the store.
const char* built_text(const redgem::CliOptions& options, redgem::BuildTarget target) {
  using redgem::BuildTarget;
  if (target != BuildTarget::Android) return "project.cli.built";
  return options.android_bundle ? "project.cli.built_bundle" : "project.cli.built_for_phone";
}

// What a build says it made, and what to do with it.
void say_built(const redgem::CliOptions& options, redgem::BuildTarget target, const std::filesystem::path& executable) {
  using namespace redgem;
  std::cout << tr(built_text(options, target), {{"out_dir", options.build_dir.string()},
                                                {"target", build_target_name(target)},
                                                {"executable", executable.string()}})
            << "\n";
}

int build(const redgem::CliOptions& options) {
  using namespace redgem;
  std::string error;
  const BuildTarget target = target_of(options);
  const AndroidFormat format = options.android_bundle ? AndroidFormat::Bundle : AndroidFormat::Apk;
  const GameLayout layout = options.loose ? GameLayout::Loose : GameLayout::Packed;
  const auto executable = build_game_for(options.game_dir, options.build_dir, target, error, format, layout);
  if (!executable) {
    log::error(error);
    return kExitFailure;
  }
  say_built(options, target, *executable);
  return kExitSuccess;
}

// What a developer tool answered, said where it belongs; its exit code.
int said(const redgem::tools::ToolResult& result) {
  std::cout << result.out;
  std::cerr << result.err;
  if (!result.err.empty() && result.err.back() != '\n') std::cerr << "\n";
  return result.exit_code;
}

// What each way of running the program does.
struct Mode {
  redgem::RunMode mode;
  int (*run)(const redgem::CliOptions&);
};
constexpr Mode kModes[] = {
    {redgem::RunMode::Help, show_help},  {redgem::RunMode::Version, show_version}, {redgem::RunMode::NewGame, new_game},
    {redgem::RunMode::BuildGame, build}, {redgem::RunMode::Editor, run_editor},    {redgem::RunMode::Game, play_game},
};

int run_mode(const redgem::CliOptions& options) {
  for (const Mode& known : kModes) {
    if (known.mode == options.mode) return known.run(options);
  }
  return redgem::kExitFailure;
}

// Whatever goes wrong while running is said, and fails the run.
template <typename Run>
int reporting_errors(Run run) {
  try {
    return run();
  } catch (const std::exception& error) {
    redgem::log::error(error.what());
    return redgem::kExitFailure;
  }
}

// The texts redgem shows, its own and those of the games it plays, in its user's language.
void set_up_texts() {
  using namespace redgem;
  add_core_texts();  // (why a game turned this machine away)
  add_game_texts();
  add_editor_texts();
  add_project_texts();
  translations::use_language(language_for_run());
}

// What the command line asks for, done. (Reading the line is inside the same net as the running:
// nothing a user types ends the program without a word.)
int run_command_line(const std::vector<std::string>& args) {
  using namespace redgem;
  set_up_texts();
  if (!args.empty() && args.front() == "mcp")
    return tools::run_mcp_command(std::vector<std::string>(args.begin() + 1, args.end()));
  if (const auto tool = tools::run_tool_command(args)) return said(*tool);
  const CliResult cli = parse_cli(args);
  const std::string problem = cli.ok ? missing_game_folder(cli.options) : cli.error;
  if (!problem.empty()) {
    std::cerr << problem << "\n\n" << usage();
    return kExitUsage;
  }
  return run_mode(cli.options);
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  return reporting_errors([&args] { return run_command_line(args); });
}
