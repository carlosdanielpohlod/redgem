#include "project/mcp_net_tool.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "project/net_run.hpp"

namespace redgem::tools::mcp {
namespace {

constexpr const char* kServerHost = "server";
constexpr int kMostLatencyMs = 500;  // latency_ms and jitter_ms alike
constexpr int kMostDropPercent = 100;

// `key` as a whole number from 0 to `most`, refused past that, and nothing when left out: the
// schema says the same, and a caller that skips it hears why here instead of playing a
// different game. `where` names the argument it sits in, for a guest_links entry's fields.
std::optional<int> bounded_field(const Json& args, const char* key, int most, const std::string& where) {
  if (!args.contains(key)) return std::nullopt;
  const Json& given = args[key];
  if (!given.is_number_integer() || given < 0 || given > most)
    throw std::invalid_argument(where + key + ": a whole number from 0 to " + std::to_string(most));
  return given.get<int>();
}

int bounded_arg(const Json& args, const char* key, int most) { return bounded_field(args, key, most, "").value_or(0); }

// One guest_links entry: any of the three settings, each left out keeping the run's.
GuestLink guest_link_of(const Json& entry, const std::string& where) {
  if (!entry.is_object())
    throw std::invalid_argument(where + "an object with latency_ms, jitter_ms and drop_percent, any left out");
  for (const auto& [key, ignored] : entry.items())
    if (key != "latency_ms" && key != "jitter_ms" && key != "drop_percent") {
      std::string problem = where + "unknown setting: ";
      problem += key;
      problem += " (accepted: latency_ms, jitter_ms, drop_percent)";
      throw std::invalid_argument(problem);
    }
  GuestLink link;
  link.latency_ms = bounded_field(entry, "latency_ms", kMostLatencyMs, where);
  link.jitter_ms = bounded_field(entry, "jitter_ms", kMostLatencyMs, where);
  link.drop_percent = bounded_field(entry, "drop_percent", kMostDropPercent, where);
  return link;
}

// The settings each guest was given of its own (guest_links, in guest order): an entry a guest
// at most, each field left out keeping the run's setting.
std::vector<GuestLink> guest_links_of(const Json& args, int guests) {
  if (!args.contains("guest_links")) return {};
  const Json& links = args["guest_links"];
  if (!links.is_array())
    throw std::invalid_argument("guest_links: a list of settings, an entry a guest, in guest order");
  if (static_cast<long long>(links.size()) > guests)
    throw std::invalid_argument("guest_links: " + std::to_string(links.size()) + " entries for " +
                                std::to_string(guests) + " guests; an entry a guest, in guest order");
  std::vector<GuestLink> given;
  given.reserve(links.size());
  for (std::size_t at = 0; at < links.size(); ++at)
    given.push_back(guest_link_of(links[at], "guest_links item " + std::to_string(at + 1) + ": "));
  return given;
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
  request.guest_links = guest_links_of(args, request.guests);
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
