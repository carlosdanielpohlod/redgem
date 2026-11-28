#include "project/mcp_crash_tool.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/crash_report.hpp"
#include "core/files.hpp"
#include "core/safe_path.hpp"
#include "editor/editor_logic.hpp"
#include "project/game_build.hpp"
#include "project/game_templates.hpp"
#include "project/symbolize_command.hpp"

namespace redgem::tools::mcp {
namespace {

namespace fs = std::filesystem;

constexpr const char* kNoReports =
    "no crash reports: a built game writes one in the crashes folder of its players' folder when it crashes";

fs::path game_folder(const Options& options) { return fs::weakly_canonical(fs::absolute(options.game)); }

fs::path crashes(const Options& options) {
  crash::CrashSetup setup;
  setup.game_dir = options.game;
  setup.show_dialog = false;
  return crash::crash_folder_for(setup);
}

// The reports' names, newest first (their names sort as their moments).
std::vector<std::string> report_names(const fs::path& folder) {
  std::vector<std::string> names;
  std::error_code fs_error;
  for (const auto& entry : fs::directory_iterator(folder, fs_error)) {
    const std::string name = entry.path().filename().string();
    if (entry.is_regular_file(fs_error) && crash::is_crash_report_name(name)) names.push_back(name);
  }
  std::sort(names.rbegin(), names.rend());
  return names;
}

Json listed(const Options& options, const Json& args) {
  const fs::path folder = crashes(options);
  const std::vector<std::string> names = report_names(folder);
  if (names.empty()) return tool_result(kNoReports);
  const std::size_t shown = std::min(names.size(), args.value("limit", kDefaultCrashReports));
  std::string text = folder.u8string() + ": " + std::to_string(names.size()) + " report(s)\n";
  std::error_code fs_error;
  for (std::size_t index = 0; index < shown; ++index)
    text += names[index] + " " + std::to_string(fs::file_size(folder / names[index], fs_error)) + " bytes\n";
  if (shown < names.size()) text += "... " + std::to_string(names.size() - shown) + " older (raise limit)\n";
  return tool_result(text);
}

// Whether `name` is a report's own name, with no folder in it ("crash-../x.log" is none).
bool names_a_report(const std::string& name) {
  return crash::is_crash_report_name(name) && name.find_first_of("/\\") == std::string::npos;
}

// The text of the report `name` names: only a report of the crashes folder.
std::string report_text(const Options& options, const Json& args) {
  if (!args.contains("name")) throw std::invalid_argument("read and symbolize need name (list gives them)");
  const std::string name = args["name"];
  if (!names_a_report(name)) throw std::invalid_argument("name must be a report's name, as list gives it: " + name);
  const auto bytes = read_file_up_to(crashes(options) / name, kMostReportBytes);
  if (!bytes) throw std::invalid_argument("no report " + name + " of at most 64 KiB; list gives the reports");
  return {bytes->begin(), bytes->end()};
}

// Where the symbols are: a folder next to the game, its own build's unless `symbols` names another.
fs::path symbols_folder(const Options& options, const Json& args) {
  const fs::path game = game_folder(options);
  if (!args.contains("symbols"))
    return game.parent_path() /
           editor_logic::build_folder_name(game.filename().string(), build_target_name(host_build_target()), true);
  const std::string name = args["symbols"];
  if (!valid_game_name(name))
    throw std::invalid_argument("symbols must be a folder name next to the game: letters, digits, spaces, - and _");
  return game.parent_path() / name;
}

Json symbolized(const Options& options, const Json& args) {
  const std::string report = report_text(options, args);
  const auto tool = addr2line_here();
  if (!tool) throw std::invalid_argument("symbolize needs llvm-addr2line or addr2line on the PATH");
  const ToolResult result = symbolize_report(report, symbols_folder(options, args), addr2line_resolver(*tool));
  return tool_result(result.out + result.err, result.exit_code != kExitSuccess);
}

void refuse_misplaced(const std::string& action, const Json& args) {
  if (action != "list" && args.contains("limit")) throw std::invalid_argument("limit is only accepted by list");
  if (action != "symbolize" && args.contains("symbols"))
    throw std::invalid_argument("symbols is only accepted by symbolize");
}

}  // namespace

Json crash_reports_tool(const Options& options, const Json& args) {
  const std::string action = args.at("action");
  refuse_misplaced(action, args);
  if (action == "list") return listed(options, args);
  if (action == "read") return tool_result(report_text(options, args));
  return symbolized(options, args);
}

}  // namespace redgem::tools::mcp
