#include "project/mcp_crash_tool.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/bundled_game.hpp"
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

fs::path crashes_of(const fs::path& game_dir) {
  crash::CrashSetup setup;
  setup.game_dir = game_dir;
  setup.show_dialog = false;
  return crash::crash_folder_for(setup);
}

// The game's own build, next to it, as the editor's Build and MCP's build make it.
fs::path own_build(const Options& options) {
  const fs::path game = game_folder(options);
  return game.parent_path() /
         editor_logic::build_folder_name(game.filename().string(), build_target_name(host_build_target()), true);
}

// The folders the game's reports may be in: its players' folder, and its build's when it has one
// (a game.json with no title names that folder after where the game is, and a build is elsewhere).
std::vector<fs::path> report_folders(const Options& options) {
  std::vector<fs::path> folders{crashes_of(options.game)};
  const fs::path built = own_build(options) / kBundledGameFolder;
  std::error_code fs_error;
  if (!fs::is_directory(built, fs_error)) return folders;
  const fs::path folder = crashes_of(built);
  if (folder != folders.front()) folders.push_back(folder);
  return folders;
}

struct Report {
  std::string name;
  fs::path folder;
};

void add_reports(const fs::path& folder, std::vector<Report>& reports) {
  std::error_code fs_error;
  for (const auto& entry : fs::directory_iterator(folder, fs_error)) {
    const std::string name = entry.path().filename().string();
    if (entry.is_regular_file(fs_error) && crash::is_crash_report_name(name)) reports.push_back({name, folder});
  }
}

// Every report, newest first (their names sort as their moments).
std::vector<Report> reports_of(const Options& options) {
  std::vector<Report> reports;
  for (const fs::path& folder : report_folders(options)) add_reports(folder, reports);
  std::sort(reports.begin(), reports.end(), [](const Report& a, const Report& b) { return a.name > b.name; });
  return reports;
}

std::string size_of(const fs::path& file) {
  std::error_code fs_error;
  const std::uintmax_t bytes = fs::file_size(file, fs_error);
  return fs_error ? std::string("size unknown") : std::to_string(bytes) + " bytes";
}

std::string folders_text(const Options& options) {
  std::string text;
  for (const fs::path& folder : report_folders(options)) text += (text.empty() ? "" : ", ") + folder.u8string();
  return text;
}

Json listed(const Options& options, const Json& args) {
  const std::vector<Report> reports = reports_of(options);
  if (reports.empty()) return tool_result(std::string(kNoReports) + " (looked in " + folders_text(options) + ")");
  const std::size_t shown = std::min(reports.size(), args.value("limit", kDefaultCrashReports));
  std::string text = std::to_string(reports.size()) + " report(s) in " + folders_text(options) + "\n";
  for (std::size_t index = 0; index < shown; ++index)
    text += reports[index].name + " " + size_of(reports[index].folder / reports[index].name) + "\n";
  if (shown < reports.size()) text += "... " + std::to_string(reports.size() - shown) + " older (raise limit)\n";
  return tool_result(text);
}

// Whether `name` is a report's own name, with no folder in it ("crash-../x.log" is none).
bool names_a_report(const std::string& name) {
  return crash::is_crash_report_name(name) && name.find_first_of("/\\") == std::string::npos;
}

// The report `name` names, in the first of the game's report folders that has it.
fs::path report_file(const Options& options, const std::string& name) {
  std::error_code fs_error;
  for (const fs::path& folder : report_folders(options))
    if (fs::is_regular_file(folder / name, fs_error)) return folder / name;
  throw std::invalid_argument("no report " + name + "; list gives the reports");
}

// The text of the report `name` names: only a report of the game's report folders.
std::string report_text(const Options& options, const Json& args) {
  if (!args.contains("name")) throw std::invalid_argument("read and symbolize need name (list gives them)");
  const std::string name = args["name"];
  if (!names_a_report(name)) throw std::invalid_argument("name must be a report's name, as list gives it: " + name);
  const auto bytes = read_file_up_to(report_file(options, name), kMostReportBytes);
  if (!bytes) throw std::invalid_argument("report " + name + " is not a readable file of at most 64 KiB");
  return {bytes->begin(), bytes->end()};
}

// Where the symbols are: a folder next to the game, its own build's unless `symbols` names another.
fs::path symbols_folder(const Options& options, const Json& args) {
  if (!args.contains("symbols")) return own_build(options);
  const std::string name = args["symbols"];
  if (!valid_game_name(name))
    throw std::invalid_argument("symbols must be a folder name next to the game: letters, digits, spaces, - and _");
  return game_folder(options).parent_path() / name;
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
