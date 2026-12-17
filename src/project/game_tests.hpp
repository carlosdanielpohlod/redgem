#pragma once

// A game's own tests (tests/*_test.rb) run for `redgem check --run-tests` by redgem-test, the
// program beside this one, which knows how (`redgem-test --all <game>`): this program has no test
// code in it.

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace redgem::tools {

// How long a game's tests may run before they are stopped: long enough for a suite of system
// tests, short enough that a test that never ends does not hold its caller (an MCP server, say)
// for good. `redgem check --tests-timeout` and MCP's `tests_timeout` give another, up to the most.
inline constexpr std::chrono::seconds kDefaultTestsLimit{120};
inline constexpr std::chrono::seconds kMostTestsLimit{600};

struct TestsRun {
  std::size_t passed = 0;
  std::vector<std::string> failures;  // a line each: the file, and the first error it said
  std::string problem;                // when the tests could not be run at all, or ran past their limit
};

// Runs every test of the game with `tester` (redgem-test), keeping what it says in `scratch`, for
// at most `limit`: past it the tester is stopped (with what it started) and the run's problem
// says so, keeping the results it had already said.
TestsRun run_game_tests(const std::filesystem::path& game_dir, const std::filesystem::path& tester,
                        const std::filesystem::path& scratch, std::chrono::milliseconds limit = kDefaultTestsLimit);

// What redgem-test said, read: its lines that say how each file went ("PASS ..." / "FAIL ...").
TestsRun read_tests_run(const std::string& said);

// Where redgem-test is: beside this program.
std::filesystem::path tester_beside_this_program();

}  // namespace redgem::tools
