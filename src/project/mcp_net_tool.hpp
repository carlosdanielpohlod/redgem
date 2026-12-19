#pragma once

// MCP's `game_net` tool: the saved game played as a host (a player, or a dedicated server) and
// guests that join it, in this process over this computer's own network, each guest's link
// holding what it carries `latency_ms` each way, varying by `jitter_ms`, and every machine
// dropping `drop_percent` of its datagrams (see net_run.hpp).

#include "project/mcp_tools.hpp"

namespace redgem::tools::mcp {

Json game_net(const Options& options, const Json& args);

}  // namespace redgem::tools::mcp
