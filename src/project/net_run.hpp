#pragma once

// A saved game played as several machines at once, in this process, over this computer's own
// network: a host (a machine that plays and hosts, or a dedicated server that only hosts, as
// redgem-server does) and guests that join it, each through a link of its own that holds what it
// carries for a while each way (net/middleman.hpp), as a network far away would, the hold
// varying when asked, and a guest may be given a lag, a jitter and a drop of its own in place
// of the run's; and every machine may lose a share of the datagrams it sends, as a real
// network loses some. The frames go in real time, as the network's own timers do. What MCP's
// game_net answers.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace redgem::tools {

inline constexpr int kDefaultNetGuests = 1;
inline constexpr int kMostNetGuests = 7;
inline constexpr long long kDefaultNetFrames = 180;  // three seconds at the default tick

// One guest's own link, where it differs from the run's: a field left out keeps the run's
// setting, so an entry may say only what makes that guest's network its own (a far guest beside
// a near one, a lossy one beside a clean one). The drop is of the datagrams that guest sends;
// what the host or the server sends drops at the run's drop_percent, the same to every guest.
struct GuestLink {
  std::optional<int> latency_ms;
  std::optional<int> jitter_ms;
  std::optional<int> drop_percent;
};

struct NetRunRequest {
  std::filesystem::path game_dir;
  std::string scene;  // "main" is scene.glb
  int guests = kDefaultNetGuests;
  bool dedicated = false;  // a dedicated server hosts, not a player
  long long frames = kDefaultNetFrames;
  int latency_ms = 0;                    // one way, on each guest's link
  int jitter_ms = 0;                     // the lag varies by up to this either way, guest by guest
  int drop_percent = 0;                  // of the datagrams each machine sends, lost on the way
  std::vector<GuestLink> guest_links;    // per guest, in guest order; guests past it keep the above
  std::optional<std::string> print;      // read on every machine at the end
  std::optional<std::string> assertion;  // true on every machine at the end, or the run failed
};

struct NetRunResult {
  bool failed = false;  // the game could not be played so, or an assert was not true
  std::string text;     // a line or a few per machine, and what the game's scripts said
};

NetRunResult run_network_game(const NetRunRequest& request);

}  // namespace redgem::tools
