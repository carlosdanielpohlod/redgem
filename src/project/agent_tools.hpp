#pragma once

// What the editor's Agent panel hands an agent: `redgem mcp <game> --editor <connection>` as its
// MCP server, with the editor's local bridge enabled the first time a session asks for it.

#include <memory>
#include <string>

#include "editor/editor_options.hpp"
#include "project/editor_bridge.hpp"

namespace redgem {

// The hooks for one editor; `bridge` (the editor's, when --editor-bridge already enabled it) must
// outlive the editor's run, and is enabled into when still empty (answering game_eval with
// `ruby_eval`, listening at `bridge_address`: see enable_editor_bridge).
AgentHooks agent_hooks(std::unique_ptr<tools::EditorBridge>& bridge, bool ruby_eval = false,
                       const std::string& bridge_address = {});

}  // namespace redgem
