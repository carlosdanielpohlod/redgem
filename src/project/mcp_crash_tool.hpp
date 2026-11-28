#pragma once

// MCP's crash_reports tool: the reports a built game wrote when it crashed (app/crash_report.hpp),
// in the crashes folder of its players' folder, beside its save.
//
//   list        the reports, newest first: a line each with its name and size (`limit`, default 10)
//   read        one report by `name`, its first kMostReportBytes
//   symbolize   one report with its frames' functions and file:line (as `redgem symbolize`), from
//               the symbols in `symbols`, a folder next to the game (default: its build folder)
//
// It only reads: addresses are looked up by llvm-addr2line or addr2line from the PATH.

#include <cstddef>

#include "project/mcp_tools.hpp"

namespace redgem::tools::mcp {

inline constexpr std::size_t kDefaultCrashReports = 10;
// The most of a report read or symbolized: a report is a few kilobytes; a bigger file is no report.
inline constexpr std::size_t kMostReportBytes = 64 * 1024;

Json crash_reports_tool(const Options& options, const Json& args);

}  // namespace redgem::tools::mcp
