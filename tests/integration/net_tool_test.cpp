// MCP's game_net tool: a saved game played as a host and guests at once, over this computer's own
// network, with a link of each guest's own that may lag and vary, datagrams dropped on the way,
// and a dedicated server in the host's place.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "project/mcp_tools.hpp"
#include "scene/scene_ids.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::tools;
using mcp::Json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kTool = "game_net";
constexpr int kOneSecond = 60;  // frames at the default tick

// The sandbox game in a folder of its own, with `settings` as its game.json.
struct Game {
  fs::path dir = test::temp_root() / ("redgem-net-tool-" + make_scene_id());
  explicit Game(const std::string& settings = "{}") {
    fs::copy(test::fixture("games/sandbox"), dir, fs::copy_options::recursive);
    std::ofstream(dir / "game.json") << settings;
  }
  ~Game() {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  Json call(const Json& args) const { return mcp::invoke({dir, false, {}}, kTool, args); }
};

std::string text_of(const Json& result) { return result["content"][0]["text"]; }
bool has(const Json& result, const std::string& part) { return text_of(result).find(part) != std::string::npos; }
bool failed(const Json& result) { return result["isError"].get<bool>(); }

}  // namespace

TEST_CASE("game_net hosts the game on one machine and has the others join it") {
  const Game game;
  const Json result = game.call({{"players", 2}, {"frames", kOneSecond}, {"print", "Network.id"}});
  REQUIRE_MESSAGE(!failed(result), text_of(result));
  CHECK(has(result, "host: online as #1, peers [2, 3]"));
  CHECK(has(result, "guest 1: online as #2"));
  CHECK(has(result, "guest 2: online as #3"));
  CHECK(has(result, "its link carried "));
  CHECK(has(result, "  print: 3"));
  CHECK(has(result, "  input commands dropped: old 0, overflow 0, caught_up 0, oversized 0"));
  CHECK(has(result, "network.max_players"));
}

TEST_CASE("game_net fails when the assert is not true on a machine, and names it") {
  const Game game;
  const Json result = game.call({{"frames", kOneSecond}, {"assert", "Network.host?"}});
  CHECK(failed(result));
  CHECK(has(result, "assert is not true on guest 1"));
  CHECK(game.call({{"frames", kOneSecond}, {"assert", "Network.online?"}})["isError"] == false);
}

TEST_CASE("game_net's lag holds a guest's link, and says when it is past what the host rewinds") {
  const Game game(R"({"network": {"max_rewind_ms": 150}})");
  const Json result = game.call({{"frames", kOneSecond * 2}, {"latency_ms", 100}});
  REQUIRE_MESSAGE(!failed(result), text_of(result));
  CHECK(has(result, "guest 1: online as #2"));
  CHECK(has(result, "6 frames (100 ms) each way"));
  CHECK(has(result, "goes back 150 ms at most"));
  CHECK(has(result, "past max_rewind_ms"));
}

TEST_CASE("game_net keeps a guest out of a game that is full") {
  const Game game(R"({"network": {"max_players": 2}})");
  const Json result = game.call({{"players", 2}, {"frames", kOneSecond}});
  CHECK(has(result, "the game holds 2 players"));
  CHECK(has(result, "guest 1: online as #2"));
  CHECK(has(result, "guest 2: not in the game: \"the game is full: no place is left of the 2 it has\""));
  // (Through a lagging link the refusal comes too, before the hang-up.)
  // (Two seconds: a slow machine needs more than one for the join and refusal to cross the lag.)
  const Json lagged = game.call({{"players", 2}, {"frames", kOneSecond * 2}, {"latency_ms", 100}});
  CHECK(has(lagged, "guest 1: online as #2"));
  CHECK(has(lagged, "guest 2: not in the game: \"the game is full: no place is left of the 2 it has\""));
}

TEST_CASE("game_net with a dedicated server: the guests join its room, and print reads its game") {
  const Game game;
  const Json result =
      game.call({{"host", "server"}, {"players", 2}, {"frames", kOneSecond}, {"print", "Network.server?"}});
  REQUIRE_MESSAGE(!failed(result), text_of(result));
  CHECK(has(result, "server: status: 1/1 rooms, 2 players"));
  CHECK(has(result, "  room 1: 2 players, input commands dropped: old 0"));
  CHECK(has(result, "  print: true"));
  CHECK(has(result, "guest 1: online as #2"));
  CHECK(has(result, ", room "));
  CHECK_THROWS_AS(game.call({{"host", "server"}, {"scene", "main"}}), std::invalid_argument);
}

TEST_CASE("game_net with a dedicated server whose room is full says why the guest was turned away") {
  const Game game(R"({"network": {"max_players": 2}})");
  const Json result = game.call({{"host", "server"}, {"players", 3}, {"frames", kOneSecond}});
  CHECK(has(result, "server: status: 1/1 rooms, 2 players"));
  CHECK(has(result, "not in the game: \"the game is full: no place is left of the 2 it has\""));
}

TEST_CASE("game_net's lag varies with jitter_ms, and drop_percent drops datagrams, not the game") {
  const Game game;
  const Json result = game.call({{"players", 2},
                                 {"frames", kOneSecond * 3},
                                 {"latency_ms", 50},
                                 {"jitter_ms", 50},
                                 {"drop_percent", 25},
                                 {"assert", "Network.online?"}});
  REQUIRE_MESSAGE(!failed(result), text_of(result));
  // (Which guest is #2 and which #3 is the jitter's to decide: their joins cross at their own pace.)
  CHECK(has(result, "guest 1: online as #"));
  CHECK(has(result, "guest 2: online as #"));
  CHECK(has(result, "3 frames (50 ms) each way, varying by up to 3 frames (50 ms) either way"));
  CHECK(has(result, "about 25% of the datagrams on each guest's link (poses and input commands, each way)"));
  // A dedicated server's guests drop their share each way too, and still join it.
  const Json served = game.call({{"host", "server"},
                                 {"frames", kOneSecond * 3},
                                 {"jitter_ms", 50},
                                 {"drop_percent", 25},
                                 {"assert", "Network.online?"}});
  REQUIRE_MESSAGE(!failed(served), text_of(served));
  CHECK(has(served, "server: status: 1/1 rooms, 1 players"));
  CHECK(has(served, "holds what it carries up to 3 frames (50 ms) each way, varying"));
  CHECK(has(served, "about 25% of the datagrams on each guest's link (poses and input commands, each way)"));
  // Past their limits, the call is refused before anything plays.
  CHECK_THROWS_AS(game.call({{"latency_ms", 501}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"jitter_ms", 501}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"jitter_ms", -1}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"drop_percent", 101}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"drop_percent", -1}}), std::invalid_argument);
}

TEST_CASE("game_net's guest_links give each guest a lag, a jitter and a drop of its own") {
  const Game game(R"({"network": {"max_rewind_ms": 250}})");
  // Guest 1 is far, varying and lossy; guest 2 is near and clean, keeping only the run's drop.
  // The run's own lag is neither guest's, and no drop is the host's to keep: each guest's link
  // drops each way, what the host sends that guest included.
  const Json result =
      game.call({{"players", 2},
                 {"frames", kOneSecond * 3},
                 {"latency_ms", 50},
                 {"drop_percent", 5},
                 {"guest_links", Json::parse(R"([{"latency_ms": 100, "jitter_ms": 50, "drop_percent": 25},)"
                                             R"({"latency_ms": 0, "jitter_ms": 0}])")},
                 {"assert", "Network.online?"}});
  REQUIRE_MESSAGE(!failed(result), text_of(result));
  CHECK(has(result, "guest 1: online as #"));
  CHECK(has(result, "guest 2: online as #"));
  CHECK(has(result,
            "guest 1's link holds what it carries 6 frames (100 ms) each way, varying by up to 3 frames "
            "(50 ms) either way from chunk to chunk: what guest 1 does reaches the host 200 ms"));
  CHECK(has(result, "past max_rewind_ms when the lag is at its worst"));
  CHECK(has(result, "guest 2's link holds nothing back"));
  CHECK(has(result, "about 25% of the datagrams on guest 1's link (poses and input commands, each way)"));
  CHECK(has(result, "about 5% of the datagrams on guest 2's link (poses and input commands, each way)"));
  CHECK(!has(result, "each guest's link"));
  CHECK(!has(result, "to every guest"));
  // A guest past the list keeps the run's settings, said of that guest alone; what a server
  // sends a guest meets that guest's link, as what a host sends does.
  const Json shorter = game.call({{"host", "server"},
                                  {"players", 2},
                                  {"frames", kOneSecond * 2},
                                  {"latency_ms", 50},
                                  {"drop_percent", 5},
                                  {"guest_links", Json::parse(R"([{"latency_ms": 0}])")}});
  REQUIRE_MESSAGE(!failed(shorter), text_of(shorter));
  CHECK(has(shorter, "server: status: 1/1 rooms, 2 players"));
  CHECK(has(shorter, "guest 1's link holds nothing back"));
  CHECK(has(shorter, "guest 2's link holds what it carries 3 frames (50 ms) each way"));
  CHECK(has(shorter, "about 5% of the datagrams on guest 1's link (poses and input commands, each way)"));
  CHECK(has(shorter, "about 5% of the datagrams on guest 2's link (poses and input commands, each way)"));
  CHECK(!has(shorter, "to every guest"));
  // Past their limits, or more entries than guests, the call is refused before anything plays.
  CHECK_THROWS_AS(game.call({{"players", 1}, {"guest_links", Json::parse("[{}, {}]")}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"guest_links", Json::parse(R"([{"latency_ms": 501}])")}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"guest_links", Json::parse(R"([{"jitter_ms": -1}])")}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"guest_links", Json::parse(R"([{"drop_percent": 101}])")}}), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"guest_links", Json::parse(R"([{"lag_ms": 10}])")}}), std::invalid_argument);
}
