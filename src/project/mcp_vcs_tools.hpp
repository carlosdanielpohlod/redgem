#pragma once

// MCP's version control tools, on the game's folder as the editor's Changes panel works on it
// (editor/vcs): they read and save what is on disk, so an agent saves the editor's edits first.
//
//   vcs_status   the branch, what is not pushed or pulled yet, and the changed files (reads only)
//   vcs_history  the last versions, of one file when `file` is given (reads only)
//   vcs_commit   saves every change as a version with `message`, and pushes it when the game is
//                published. Refused when a file is too large for GitHub without LFS.
//
// Setting the folder up and publishing it are the editor's: they need a person to sign in.

#include "project/mcp_tools.hpp"

namespace redgem::tools::mcp {

Json vcs_status_tool(const Options& options, const Json& args);
Json vcs_history_tool(const Options& options, const Json& args);
Json vcs_commit_tool(const Options& options, const Json& args);

}  // namespace redgem::tools::mcp
