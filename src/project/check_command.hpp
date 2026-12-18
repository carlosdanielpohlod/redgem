#pragma once

// `redgem check <game> [--run-tests] [--tests-timeout <seconds>] [--all]`: whether a game is in
// order, said short. Every script compiles; every scene reads; every script a scene attaches is
// there and defines its class; every picture a scene names is there; every dialogue reads, leads
// somewhere and has its texts; every quest reads, can be done and names dialogues and items that
// are there. With --run-tests, the game's own tests run too (tests/*_test.rb, with redgem-test),
// stopped after --tests-timeout seconds (120 by default) so a test that never ends holds nobody
// for good. A line per problem ("error scripts/coin.rb:12: ..."), at most a screenful unless
// --all, then one line of summary. It ends with an error when anything is wrong.

#include <string>
#include <vector>

#include "project/game_checks.hpp"
#include "project/tool_line.hpp"

namespace redgem::tools {

inline constexpr const char* kCheckCommand = "check";
inline constexpr const char* kRunTestsOption = "--run-tests";
inline constexpr const char* kTestsTimeoutOption = "--tests-timeout";

ToolResult run_check_command(const std::vector<std::string>& args);

// The line that ends a check: how many errors and warnings it found, and in how much.
std::string check_summary(const CheckReport& report);

}  // namespace redgem::tools
