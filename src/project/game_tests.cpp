#include "project/game_tests.hpp"

#include <optional>
#include <sstream>

#include "app/encoder_process.hpp"
#include "core/files.hpp"
#include "core/platform.hpp"
#include "core/translations.hpp"

namespace redgem::tools {
namespace {

namespace fs = std::filesystem;

constexpr const char* kTesterName = "redgem-test";
// What redgem-test is asked, and how it says how each file went (see testing/game_test_suite.hpp).
constexpr const char* kAllOption = "--all";
constexpr const char* kWorkOption = "--work";
constexpr const char* kPassedMark = "PASS ";
constexpr const char* kFailedMark = "FAIL ";
constexpr const char* kOutputFile = "tests-said.txt";
constexpr const char* kWorkFolder = "work";
constexpr int kSucceeded = 0;  // the exit code of a program that ended well

bool starts_with(const std::string& text, const char* start) { return text.rfind(start, 0) == 0; }

// The limit as a person reads it: whole seconds where it is whole, milliseconds where it is not
// (a test's short limit).
std::string limit_text(std::chrono::milliseconds limit) {
  const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(limit);
  if (seconds == limit) return std::to_string(seconds.count()) + " s";
  return std::to_string(limit.count()) + " ms";
}

// Whether redgem-test failed without saying which file did (it crashed, or did not understand
// what it was asked): no test can then be taken as passed.
bool ended_unsaid(const ProcessEnd& end, const TestsRun& run) {
  return (!end.started || !end.exited || end.code != kSucceeded) && run.failures.empty();
}

// What went wrong with the run as a whole, when something did: it ran past its limit and was
// stopped, or it ended without saying how the tests went.
std::string problem_of(const ProcessEnd& end, const TestsRun& run, std::chrono::milliseconds limit) {
  if (end.timed_out) return tr("project.check.tests_timed_out", {{"limit", limit_text(limit)}});
  if (ended_unsaid(end, run))
    return tr("project.check.tester_failed", {{"status", std::to_string(end.code)}});
  return {};
}

}  // namespace

TestsRun read_tests_run(const std::string& said) {
  TestsRun run;
  std::stringstream stream(said);
  for (std::string line; std::getline(stream, line);) {
    if (starts_with(line, kPassedMark)) ++run.passed;
    if (starts_with(line, kFailedMark)) run.failures.push_back(line.substr(std::string(kFailedMark).size()));
  }
  return run;
}

fs::path tester_beside_this_program() {
  const bool windows = platform::this_desktop() == platform::Desktop::Windows;
  return platform::executable_path().parent_path() / platform::executable_file_name(kTesterName, windows);
}

TestsRun run_game_tests(const fs::path& game_dir, const fs::path& tester, const fs::path& scratch,
                        std::chrono::milliseconds limit) {
  if (!fs::exists(tester)) return TestsRun{0, {}, tr("project.check.no_tester", {{"tester", tester.string()}})};
  const fs::path output = scratch / kOutputFile;
  const std::vector<std::string> words{tester.string(), kAllOption, game_dir.string(), kWorkOption,
                                       (scratch / kWorkFolder).string()};
  // It reads nothing: the input of this program may be an MCP client's requests, which are not
  // the tests' to take (run_within), and what it logs, the details, is thrown away. Past the
  // limit it is stopped, with what it started, so a test that never ends holds nobody for good
  // and leaves no process behind.
  const ProcessEnd end = run_within(words, output, std::nullopt, limit);
  std::string error;
  TestsRun run = read_tests_run(read_text_file(output, error).value_or(""));
  run.problem = problem_of(end, run, limit);
  return run;
}

}  // namespace redgem::tools
