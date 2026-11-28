#include "project/mcp_net_tool.hpp"

#include <optional>
#include <stdexcept>
#include <string>

#include "core/config.hpp"
#include "project/net_run.hpp"

namespace redgem::tools::mcp {
namespace {

constexpr const char* kServerHost = "server";

std::optional<std::string> text_arg(const Json& args, const char* key) {
  if (!args.contains(key)) return std::nullopt;
  return args[key].get<std::string>();
}

bool dedicated(const Json& args) { return args.value("host", std::string()) == kServerHost; }

// A server's rooms play the game's own first scene: a scene of the guests' own would not be theirs.
void require_own_scene(const Json& args) {
  if (dedicated(args) && args.contains("scene"))
    throw std::invalid_argument("scene: a server plays the game's first scene; leave scene out with host=server");
}

NetRunRequest request_of(const Options& options, const Json& args) {
  require_own_scene(args);
  NetRunRequest request;
  request.game_dir = options.game;
  request.scene = args.value("scene", std::string(config::kMainSceneName));
  request.guests = args.value("players", kDefaultNetGuests);
  request.dedicated = dedicated(args);
  request.frames = args.value("frames", kDefaultNetFrames);
  request.latency_ms = args.value("latency_ms", 0);
  request.print = text_arg(args, "print");
  request.assertion = text_arg(args, "assert");
  return request;
}

}  // namespace

Json game_net(const Options& options, const Json& args) {
  const NetRunResult result = run_network_game(request_of(options, args));
  return tool_result(result.text, result.failed);
}

}  // namespace redgem::tools::mcp
