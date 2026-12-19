#include "project/mcp_net_tool.hpp"

#include <optional>
#include <stdexcept>
#include <string>

#include "core/config.hpp"
#include "project/net_run.hpp"

namespace redgem::tools::mcp {
namespace {

constexpr const char* kServerHost = "server";
constexpr int kMostLatencyMs = 500;   // latency_ms and jitter_ms alike
constexpr int kMostDropPercent = 100;

// `key` as a whole number from 0 to `most` (0 when left out), refused past that: the schema
// says the same, and a caller that skips it hears why here instead of playing a different game.
int bounded_arg(const Json& args, const char* key, int most) {
  const int value = args.value(key, 0);
  if (value < 0 || value > most)
    throw std::invalid_argument(std::string(key) + ": a whole number from 0 to " + std::to_string(most));
  return value;
}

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
  request.latency_ms = bounded_arg(args, "latency_ms", kMostLatencyMs);
  request.jitter_ms = bounded_arg(args, "jitter_ms", kMostLatencyMs);
  request.drop_percent = bounded_arg(args, "drop_percent", kMostDropPercent);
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
