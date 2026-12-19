#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <thread>

#include <mruby.h>
#include <mruby/string.h>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "core/log.hpp"
#include "fake_clock.hpp"
#include "integration/middleman.hpp"
#include "integration/swordsman.hpp"
#include "net/socket/socket.hpp"
#include "net/traffic.hpp"
#include "server/game_server.hpp"
#include "server/server_program.hpp"
#include "server/stop_signals.hpp"
#include "socket_rounds.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr int kMaxRounds = 3000;                      // of one frame on every machine (see Online::round)
constexpr int kMostRoundsOnClock = 100 * kMaxRounds;  // (see Online::until_on)
constexpr server::RoomLimits kOneRoomOfTwo{2, 1};
constexpr server::RoomLimits kTwoRoomsOfTwo{2, 2};
constexpr server::RoomLimits kRoomy{4, 2};
constexpr server::RoomLimits kTwoRoomsOfOne{1, 2};
constexpr int kTwoThreads = 2;
constexpr int kFramesToSayHello = 30;  // of a joining player's, for its hello to be on its way
constexpr int kVisitsPerRoom = 300;    // changes each room makes to one saved value
// What a slow room's level may take to load at most (see kSlowScene): a bound, never a measure.
constexpr int kSlowLevelBudgetMs = 60 * 1000;
constexpr int kFramesWhileLoading = 30;  // of another room, played while a slow level loads
// The sandbox game's first level, which a server's room loads until the server's save says "go",
// once it says "slow"; and what counts the frames of a room.
constexpr const char* kSlowScene = R"(
class FrameCount < Behaviour
  def update(_dt) = $frames = ($frames || 0) + 1
end

class MainScene < SceneScript
  def setup
    return unless Network.server? && Save["slow"]

    Save["loading"] = true
    nil until Save["go"]
  end
end
)";
constexpr int kServedTurns = 30;
constexpr int kOneThread = 1;
// A room's sleeps on the fake clock wake this late: its turns cover more than a tick each.
constexpr double kTick = config::kDefaultFixedDeltaSeconds;  // (in doubles: the clock counts in them)
constexpr double kOversleep = kTick;
// Game time comes in whole fixed steps: it trails the clock by less than one, give or take what
// adding up its steps in floats rounds off.
constexpr double kFloatRounding = 1e-3;
constexpr double kStepTolerance = kTick + kFloatRounding;
constexpr double kClockTolerance = 1e-9;
constexpr int kFastTick = 128;
constexpr double kFastTickSeconds = 1.0 / kFastTick;
constexpr int kTooFastTick = 500;  // past config::kMaxTickHz
constexpr double kMillisecondsPerSecond = 1000.0;
constexpr double kStatusRounding = 0.0005;      // the status says milliseconds to a thousandth
constexpr double kPastMatchOverSeconds = 20.0;  // far past the seconds the platformer's server waits after a win
constexpr std::size_t kStatusReadBytes = 64 * 1024;
constexpr const char* kHeadEnd = "\r\n\r\n";
constexpr const char* kStatusGet = "GET /status HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";

std::string ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  mrb_state* mrb = engine.scripts().vm().state();
  return RSTRING_PTR(mrb_obj_as_string(mrb, result.value));
}

// What `code` gives in the game of the server's room `room`, run on that room's own thread.
std::string in_room(server::GameServer& server, const std::string& room, const std::string& code) {
  RubyResult result;
  std::string text;
  const bool visited = server.visit(room, [&](Engine& game) {
    result = game.scripts().eval(code, "test.rb");
    if (result.ok) text = RSTRING_PTR(mrb_obj_as_string(game.scripts().vm().state(), result.value));
  });
  REQUIRE(visited);
  REQUIRE_MESSAGE(result.ok, result.error);
  return text;
}

// The sandbox game in a folder of its own, with a level that may load slowly (kSlowScene), and
// scripts given the time for it (past the engine's default budget).
struct SlowGame {
  std::filesystem::path root = redgem::test::temp_root() / "redgem-slow-level-test";
  std::filesystem::path game = root / "game";

  SlowGame() {
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
    std::ofstream(game / "scripts" / "main_scene.rb") << kSlowScene;
    std::ofstream(game / "game.json") << "{\"script_budget_ms\": " << kSlowLevelBudgetMs << "}";
  }
  ~SlowGame() { std::filesystem::remove_all(root); }
};

// The sandbox game in a folder of its own, ticking at kFastTick.
struct FastGame {
  std::filesystem::path root = redgem::test::temp_root() / "redgem-fast-tick-test";
  std::filesystem::path game = root / "game";

  explicit FastGame(int tick_hz = kFastTick) {
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
    std::ofstream(game / "game.json") << "{\"tick_hz\": " << tick_hz << "}";
  }
  ~FastGame() { std::filesystem::remove_all(root); }
};

// The game time of a room and its clock's reading, both read at the same turn of the room's.
struct GameAndClock {
  double game = 0.0;
  double clock = 0.0;
};

bool online(Engine& engine) { return engine.network().state() == net::NetworkSession::State::Online; }
bool offline(Engine& engine) { return engine.network().state() == net::NetworkSession::State::Offline; }

// A dedicated server on this machine and the players who join it, each with an engine of its own.
struct Online {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-dedicated-server-test";
  server::GameServer server;
  std::vector<std::unique_ptr<Engine>> players;

  std::filesystem::path game;

  explicit Online(server::RoomLimits limits, std::filesystem::path played = fixture("games/sandbox"),
                  int threads = server::processor_count(), Clock* clock = nullptr,
                  const char* status_address = net::kThisMachine)
      : server(settings(limits, played, threads, clock, status_address)), game(std::move(played)) {
    std::filesystem::remove_all(dir);
    std::string error;
    REQUIRE_MESSAGE(server.start(error), error);
  }
  ~Online() {
    players.clear();
    std::filesystem::remove_all(dir);
  }

  static server::ServerSettings settings(server::RoomLimits limits, const std::filesystem::path& played, int threads,
                                         Clock* clock, const char* status_address) {
    server::ServerSettings settings;
    settings.clock = clock;
    settings.threads = threads;
    settings.game_dir = played;
    settings.port = 0;
    settings.limits = limits;
    settings.status.port = 0;  // (a free one: see status_port)
    settings.status.address = status_address;
    return settings;
  }

  // A player of the game; with `scene`, of that scene instead of the game's own level.
  Engine& add_player(const SceneDesc* scene = nullptr) {
    EngineOptions options;
    options.game_dir = game;
    options.scene = scene;
    options.fixed_step = true;
    options.save_file = dir / ("save" + std::to_string(players.size()) + ".json");
    auto created = Engine::create(options);
    if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
    players.push_back(std::move(std::get<std::unique_ptr<Engine>>(created)));
    Engine& player = *players.back();
    ruby(player, "$log = []; Network.on_fail { $log << :failed }; Network.on_disconnect { $log << :disconnected }");
    return player;
  }

  // The lobby's turn and a frame of every player, then a wait for something to reach a player.
  void round() {
    server.tick(config::kDefaultFixedDeltaSeconds);
    for (auto& player : players) player->frame(config::kDefaultFixedDeltaSeconds);
    wait_for_sockets();
  }

  // A room's frame at most: the rooms play on the real clock, on threads of their own, so a round
  // with nothing on its way lasts as long as one of their frames, as it did when it slept.
  void wait_for_sockets() const {
    std::vector<net::NetworkSession*> sessions;
    for (const auto& player : players) sessions.push_back(&player->network());
    test::wait_for_sessions(sessions, {}, config::kDefaultFixedDeltaSeconds);
  }

  // Whether the room with the code `room` closed (its thread let it go).
  bool closed(const std::string& room) {
    return !server.visit(room, [](Engine&) {});
  }

  bool until(const std::function<bool()>& done) {
    for (int i = 0; i < kMaxRounds; ++i) {
      round();
      if (done()) return true;
    }
    return false;
  }

  // Like until, for as long as `seconds` pass on the rooms' clock (`clock`, a test's) at most: a
  // bound kept in the rooms' own time, however fast the rounds go.
  // (kMostRoundsOnClock rounds at most besides, should the rooms stop keeping to it.)
  bool until_on(const test::FakeClock& clock, double seconds, const std::function<bool()>& done) {
    const double end = clock.now() + seconds;
    for (int i = 0; i < kMostRoundsOnClock && clock.now() < end; ++i) {
      round();
      if (done()) return true;
    }
    return false;
  }

  // Starts a new player joining: any room, or the one with `room` as its code.
  Engine& knock(const std::string& room = {}, const SceneDesc* scene = nullptr) {
    Engine& player = add_player(scene);
    const std::string asked = room.empty() ? "" : ", room: '" + room + "'";
    REQUIRE(ruby(player, "Network.join('127.0.0.1', port: " + std::to_string(server.port()) + asked + ")") == "true");
    return player;
  }

  // A new player in the game: any room, or the one with `room` as its code.
  Engine& join(const std::string& room = {}, const SceneDesc* scene = nullptr) {
    Engine& player = knock(room, scene);
    REQUIRE(until([&player] { return online(player); }));
    round();  // the others hear of it
    return player;
  }

  // What `code` gives in the game the server runs for the room `player` is in.
  std::string served(Engine& player, const std::string& code) { return in_room(server, player.network().room(), code); }

  // What the server's status port answers to `request` (a bare connection when it is empty), the
  // server's turns going on meanwhile, until it closes the connection.
  std::string ask_status(const std::string& request, const char* address = net::kThisMachine) {
    std::string error;
    net::Socket socket = net::Socket::connect_to(address, server.status_port(), error);
    REQUIRE_MESSAGE(socket.valid(), error);
    std::vector<std::uint8_t> outgoing(request.begin(), request.end());
    std::vector<std::uint8_t> answer;
    bool connected = false;
    for (int i = 0; i < kMaxRounds; ++i) {
      round();
      if (!connected) connected = socket.connect_status() == net::IoStatus::Ok;
      if (!connected) continue;
      socket.write(outgoing);
      if (socket.read(answer, kStatusReadBytes) == net::IoStatus::Closed) break;
    }
    return std::string(answer.begin(), answer.end());
  }
};

// The JSON document of an HTTP answer.
nlohmann::json body_of(const std::string& answer) {
  const std::size_t head_end = answer.find(kHeadEnd);
  REQUIRE(head_end != std::string::npos);
  return nlohmann::json::parse(answer.substr(head_end + std::string(kHeadEnd).size()));
}

// What `player`'s room says Time.elapsed is, and what `clock` reads, at one of the room's turns.
GameAndClock game_and_clock(Online& online_game, Engine& player, const Clock& clock) {
  GameAndClock read;
  RubyResult result;
  std::string elapsed;
  const bool visited = online_game.server.visit(player.network().room(), [&](Engine& game) {
    result = game.scripts().eval("Time.elapsed", "test.rb");
    if (result.ok) elapsed = RSTRING_PTR(mrb_obj_as_string(game.scripts().vm().state(), result.value));
    read.clock = clock.now();
  });
  REQUIRE(visited);
  REQUIRE_MESSAGE(result.ok, result.error);
  read.game = std::stod(elapsed);
  return read;
}

}  // namespace

TEST_CASE("players join a dedicated server by its address, in one room, and the server plays nobody") {
  Online online_game(kRoomy);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  const std::string room = first.network().room();
  CHECK(room.size() == net::kRoomCodeLetters);
  CHECK(second.network().room() == room);
  CHECK(ruby(first, "[Network.host?, Network.server?, Network.id, Network.peers, Network.players].inspect") ==
        "[false, false, 2, [1, 3], [3]]");
  CHECK(ruby(second, "[Network.host?, Network.server?, Network.id, Network.peers, Network.players].inspect") ==
        "[false, false, 3, [1, 2], [2]]");
  CHECK(ruby(second, "Network.room") == room);

  CHECK(online_game.served(first, "[Network.online?, Network.host?, Network.server?, Network.id].inspect") ==
        "[true, true, true, 1]");
  CHECK(online_game.served(first, "[Network.peers.sort, Network.players.sort].inspect") == "[[2, 3], [2, 3]]");
  CHECK(online_game.server.room_count() == 1);
  CHECK(online_game.server.player_count() == 2);
}

TEST_CASE("messages pass through a dedicated server's room, whose game hears them too") {
  Online online_game(kRoomy);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  const std::string listen = "$got = []; Network.on(:hit) { |data, from| $got << [data, from] }";
  online_game.served(first, listen);
  ruby(second, listen);
  ruby(first, listen);
  CHECK(ruby(first, "Network.emit(:hit, 3)") == "true");
  CHECK(online_game.served(first, "Network.emit(:hit, 'from the server', to: 2)") == "true");
  REQUIRE(online_game.until([&] { return ruby(second, "$got.size") == "1" && ruby(first, "$got.size") == "1"; }));
  CHECK(ruby(second, "$got.inspect") == "[[3, 2]]");
  CHECK(online_game.served(first, "$got.inspect") == "[[3, 2]]");
  CHECK(ruby(first, "$got.inspect") == "[[\"from the server\", 1]]");
}

TEST_CASE("a full room sends the next player to a room of its own, and friends join a room by its code") {
  Online online_game(kTwoRoomsOfTwo);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  Engine& third = online_game.join();
  CHECK(second.network().room() == first.network().room());
  CHECK(third.network().room() != first.network().room());
  CHECK(third.network().id() == net::kFirstGuestId);
  CHECK(online_game.server.room_count() == 2);

  Engine& friend_of_third = online_game.join(third.network().room());
  CHECK(friend_of_third.network().room() == third.network().room());
  CHECK(ruby(third, "Network.players").find(std::to_string(friend_of_third.network().id())) != std::string::npos);

  // Nowhere left: not in a full room asked for by its code, nor anywhere by quick play, nor in a
  // room nobody has.
  Engine& too_late = online_game.knock(first.network().room());
  Engine& no_room_left = online_game.knock();
  Engine& wrong_code = online_game.knock("ZZZZZZ");
  REQUIRE(online_game.until([&] { return offline(too_late) && offline(no_room_left) && offline(wrong_code); }));
  for (Engine* refused : {&too_late, &no_room_left, &wrong_code}) CHECK(ruby(*refused, "$log.inspect") == "[:failed]");
  CHECK(online_game.server.player_count() == 4);
}

TEST_CASE("a server with no place left tells the player it turns away why: a full room, or a full server") {
  Online online_game(kTwoRoomsOfTwo);
  Engine& first = online_game.join();
  constexpr int kSeats = kTwoRoomsOfTwo.max_players * kTwoRoomsOfTwo.max_rooms;
  for (int seated = 1; seated < kSeats; ++seated) online_game.join();  // (both rooms full)
  Engine& too_late = online_game.knock(first.network().room());
  Engine& no_room_left = online_game.knock();
  for (Engine* refused : {&too_late, &no_room_left}) ruby(*refused, "Network.on_fail { |why| $why = why }");
  REQUIRE(online_game.until([&] { return offline(too_late) && offline(no_room_left); }));
  CHECK(ruby(too_late, "$why") == "the game is full: no place is left of the 2 it has");
  CHECK(ruby(no_room_left, "$why") ==
        "the server is full: its rooms have no place left (of the 2 each has), and it opens no more than 2");
}

TEST_CASE("a server of one room says the game is full to a player by quick play") {
  Online online_game(kOneRoomOfTwo);
  online_game.join();
  online_game.join();
  Engine& no_room_left = online_game.knock();
  ruby(no_room_left, "Network.on_fail { |why| $why = why }");
  REQUIRE(online_game.until([&] { return offline(no_room_left); }));
  CHECK(ruby(no_room_left, "$why") == "the game is full: no place is left of the 2 it has");
}

TEST_CASE("a match that ends closes its room: its players are told, and the next get a new game") {
  Online online_game(kOneRoomOfTwo);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  const std::string old_room = first.network().room();
  online_game.served(first, "$from_the_old_match = true; Game.quit");
  REQUIRE(online_game.until([&] { return offline(first) && offline(second); }));
  CHECK(online_game.server.room_count() == 0);
  REQUIRE(online_game.until([&] { return online_game.server.room_count() == 0; }));
  CHECK(ruby(first, "$log.inspect") == "[:disconnected]");
  CHECK(ruby(second, "$log.inspect") == "[:disconnected]");

  Engine& next = online_game.join();
  CHECK(next.network().room() != old_room);
  CHECK(online_game.served(next, "$from_the_old_match.inspect") == "nil");
}

TEST_CASE("a room whose players all left closes, and its place on the server is free again") {
  Online online_game(kOneRoomOfTwo);
  Engine& first = online_game.join();
  ruby(first, "Network.leave");
  REQUIRE(online_game.until([&] { return online_game.server.room_count() == 0; }));
  Engine& next = online_game.join();
  CHECK(online(next));
  CHECK(online_game.server.room_count() == 1);
}

TEST_CASE("a room that closed between two turns of the lobby holds no place: its server never counts too many") {
  test::LogCapture said;
  Online online_game(kOneRoomOfTwo);
  Engine& first = online_game.join();
  const std::string old_room = first.network().room();
  REQUIRE_FALSE(old_room.empty());
  REQUIRE_FALSE(online_game.closed(old_room));
  ruby(first, "Network.leave");
  // The next player's hello waits at the lobby while the old room closes, before the lobby's turn.
  Engine& next = online_game.knock();
  for (int frame = 0; frame < kFramesToSayHello; ++frame) {
    next.frame(config::kDefaultFixedDeltaSeconds);
    online_game.wait_for_sockets();
  }
  bool closed = false;
  for (int visit = 0; visit < kMaxRounds && !closed; ++visit) closed = online_game.closed(old_room);
  REQUIRE(closed);
  // (Its TLS handshake takes the lobby a few turns, all of them after the old room closed.)
  REQUIRE(online_game.until([&next] { return online(next); }));
  CHECK(online_game.server.room_count() == 1);
  online_game.server.stop();  // (its rooms' threads write to the log no more)
  CHECK(said.contains("opened (1 of 1)"));
  CHECK_FALSE(said.contains("(2 of 1)"));
}

TEST_CASE("on a dedicated server the menu never opens, the game never freezes, and saves stay in memory") {
  Online online_game(kRoomy);
  Engine& player = online_game.join();
  online_game.served(player, "$menu = Scene.objects.first.add_component(GameMenu)");
  // (The next visit comes a frame later at least: the menu started meanwhile.)
  CHECK(online_game.served(player, "$menu.show(:pause); $menu.finish('Over'); [$menu.open?, Time.scale].inspect") ==
        "[false, 1.0]");
  CHECK(online_game.served(player, "Save[:best] = 3; Save[:best] == 3") == "true");
}

TEST_CASE("a dedicated server's room plays the time its clock says passed, on its own thread") {
  // (Only the room's thread sleeps on it, really, so as not to spin: the clock still says how long.)
  test::FakeClock clock(kOversleep, test::RealSleep::Yes);
  Online online_game(kRoomy, fixture("games/sandbox"), kOneThread, &clock);
  Engine& player = online_game.join();
  const GameAndClock first = game_and_clock(online_game, player, clock);
  // Each visit comes at a later turn of the room's, each turn of which covered more than a tick.
  for (int turn = 0; turn < kServedTurns; ++turn) game_and_clock(online_game, player, clock);
  const GameAndClock last = game_and_clock(online_game, player, clock);
  const double clock_passed = last.clock - first.clock;
  CHECK(clock_passed > kServedTurns * kTick);
  CHECK(std::abs(last.game - first.game - clock_passed) <= kStepTolerance);
}

TEST_CASE("the server's turns keep to its clock until it is asked to stop") {
  test::FakeClock clock;
  Online online_game(kRoomy, fixture("games/sandbox"), kOneThread, &clock);  // (no room: nothing else sleeps on it)
  const double started = clock.now();
  int turns = 0;
  bool on_time = true;
  server::serve_until(online_game.server, [&] {
    // Asked between turns: each came a tick after the one before, as the clock tells it.
    const double due = started + turns * kTick;
    on_time = on_time && std::abs(clock.now() - due) <= kClockTolerance;
    return turns++ == kServedTurns;
  });
  CHECK(on_time);
  CHECK(clock.sleeps() == kServedTurns);
  CHECK(clock.slept() == doctest::Approx(kServedTurns * kTick));
}

TEST_CASE("a server of a game at 128 Hz takes its lobby's turns at 128 Hz, and its budget is a step of it") {
  const FastGame fast;
  test::FakeClock clock;
  Online online_game(kRoomy, fast.game, kOneThread, &clock);
  CHECK(online_game.server.tick_hz() == kFastTick);
  const double started = clock.now();
  int turns = 0;
  bool on_time = true;
  server::serve_until(online_game.server, [&] {
    on_time = on_time && std::abs(clock.now() - (started + turns * kFastTickSeconds)) <= kClockTolerance;
    return turns++ == kServedTurns;
  });
  CHECK(on_time);
  CHECK(clock.slept() == doctest::Approx(kServedTurns * kFastTickSeconds));
  const nlohmann::json status = server::status_json(online_game.server.status());
  const double budget_ms = status["frame_ms"]["budget"].get<double>();
  CHECK(std::abs(budget_ms - kFastTickSeconds * kMillisecondsPerSecond) <= kStatusRounding);
}

TEST_CASE("a server not told how many players a room holds takes as many as its game does") {
  constexpr int kMatchPlayers = 20;  // 10v10
  constexpr server::RoomLimits kGamesRooms{server::kGamesPlayers, 2};
  const FastGame plain;  // (its game.json gives a tick alone)
  {
    Online online_game(kGamesRooms, plain.game, kOneThread);
    CHECK(server::status_json(online_game.server.status())["players"]["limit_per_room"] == net::kDefaultRoomSize);
  }
  std::ofstream(plain.game / "game.json") << "{\"network\": {\"max_players\": " << kMatchPlayers << "}}";
  Online online_game(kGamesRooms, plain.game, kOneThread);
  CHECK(server::status_json(online_game.server.status())["players"]["limit_per_room"] == kMatchPlayers);
}

TEST_CASE("a server of a game with a tick it cannot use warns, and runs at the default tick") {
  const FastGame too_fast(kTooFastTick);
  std::vector<std::string> warnings;
  const log::Capture capture([&](log::Level level, const std::string& message) {
    if (level == log::Level::Warning) warnings.push_back(message);
  });
  Online online_game(kRoomy, too_fast.game, kOneThread);
  CHECK(online_game.server.tick_hz() == config::kDefaultTickHz);
  const auto of_tick = [](const std::string& warning) { return warning.find("tick_hz") != std::string::npos; };
  CHECK(std::count_if(warnings.begin(), warnings.end(), of_tick) == 1);
}

TEST_CASE("a room of a game at 128 Hz plays a frame and a fixed step each 1/128 s of its clock") {
  const FastGame fast;
  test::FakeClock clock(0.0, test::RealSleep::Yes);
  Online online_game(kRoomy, fast.game, kOneThread, &clock);
  Engine& player = online_game.join();
  CHECK(std::stod(online_game.served(player, "Time.fixed_delta")) == doctest::Approx(kFastTickSeconds));
  const int first_frame = std::stoi(online_game.served(player, "Time.frame"));
  const GameAndClock first = game_and_clock(online_game, player, clock);
  for (int turn = 0; turn < kServedTurns; ++turn) game_and_clock(online_game, player, clock);
  const GameAndClock last = game_and_clock(online_game, player, clock);
  const int frames = std::stoi(online_game.served(player, "Time.frame")) - first_frame;
  const double clock_passed = last.clock - first.clock;
  CHECK(std::abs(last.game - first.game - clock_passed) <= kFastTickSeconds + kFloatRounding);
  // (The frame count is read a turn or so after the clock: it may be a few turns ahead.)
  CHECK(frames >= static_cast<int>(std::lround(clock_passed / kFastTickSeconds)));
}

TEST_CASE("a player whose connection to a full room drops gets its place back, with its id") {
  Online online_game(kOneRoomOfTwo);
  Engine& first = online_game.join();
  const std::string room = first.network().room();
  REQUIRE(in_room(online_game.server, room, "Network.reconnect_window = 20; Network.reconnect_window") == "20.0");
  test::Middleman network(online_game.server.port());
  REQUIRE(network.valid());
  net::NetworkSession dropping;
  std::vector<net::NetworkEvent> events;
  const auto until = [&](const std::function<bool()>& done) {
    return online_game.until([&] {
      network.pump();
      for (net::NetworkEvent& event : dropping.poll(config::kDefaultFixedDeltaSeconds))
        events.push_back(std::move(event));
      return done();
    });
  };
  std::string error;
  REQUIRE(dropping.join_room(net::kThisMachine, network.port(), room, error, nullptr, net::TlsTrust::unverified()));
  REQUIRE(until([&] { return dropping.state() == net::NetworkSession::State::Online; }));
  const int id = dropping.id();
  network.block(true);
  network.cut();
  REQUIRE(until([&] { return dropping.state() == net::NetworkSession::State::Reconnecting; }));
  // The room holds its place: it is still full, and the player is still in it.
  CHECK(online_game.served(first, "Network.players.size") == "2");
  network.block(false);
  REQUIRE(until([&] { return dropping.state() == net::NetworkSession::State::Online; }));
  CHECK(dropping.id() == id);
  CHECK(dropping.room() == room);
  CHECK(std::count_if(events.begin(), events.end(), [](const net::NetworkEvent& event) {
          return event.kind == net::NetworkEvent::Kind::Reconnected;
        }) == 1);
  CHECK(online_game.served(first, "Network.players.size") == "2");
  CHECK(ruby(first, "$log.inspect") == "[]");  // the other player never heard anything end
}

TEST_CASE("a player who floods a dedicated server's room is let go") {
  Online online_game(kRoomy);
  Engine& flooder = online_game.join();
  ruby(flooder, "64.times { Network.emit(:big, 'x' * 65_536) }");
  REQUIRE(online_game.until([&] { return offline(flooder); }));
  CHECK(ruby(flooder, "$log.inspect") == "[:disconnected]");
  REQUIRE(online_game.until([&] { return online_game.server.room_count() == 0; }));
}

TEST_CASE("a stopped server ends every match and tells its players") {
  Online online_game(kRoomy);
  Engine& first = online_game.join();
  online_game.server.stop();
  CHECK(online_game.server.room_count() == 0);
  REQUIRE(online_game.until([&] { return offline(first); }));
  CHECK(ruby(first, "$log.inspect") == "[:disconnected]");
}

// Lets a slow level end loading (see kSlowScene), through the room `room`; at the latest as it goes.
class SlowLevelGo {
 public:
  SlowLevelGo(server::GameServer& server, std::string room) : server_(server), room_(std::move(room)) {}
  ~SlowLevelGo() { let_go(); }
  SlowLevelGo(const SlowLevelGo&) = delete;
  SlowLevelGo& operator=(const SlowLevelGo&) = delete;

  void let_go() {
    if (gone_) return;
    gone_ = true;
    server_.visit(room_, [](Engine& game) { game.scripts().eval("Save['go'] = true", "test.rb"); });
  }

 private:
  server::GameServer& server_;
  std::string room_;
  bool gone_ = false;
};

TEST_CASE("a room loading a slow level holds up no other room: each runs on a thread of its own") {
  const SlowGame slow;
  Online online_game(kTwoRoomsOfOne, slow.game, kTwoThreads);
  Engine& first = online_game.join();
  const std::string room = first.network().room();
  online_game.served(first, "Save['slow'] = true; Scene.objects.first.add_component(FrameCount)");
  // Into a room of its own, whose level loads until the test lets it (and lets it as it ends, a
  // check failed or not, so that the server's stop never waits on it).
  SlowLevelGo go(online_game.server, room);
  Engine& second = online_game.knock();
  REQUIRE(online_game.until([&] { return online_game.served(first, "Save['loading'].inspect") == "true"; }));
  // The first room plays on meanwhile: each visit comes at a later turn of its own, a frame
  // later at least. (No player plays a frame meanwhile: nothing here waits for anyone's time.)
  const auto frames = [&] { return std::stoi(in_room(online_game.server, room, "$frames || 0")); };
  const int before = frames();
  int after = before;
  for (int visit = 0; visit < kFramesWhileLoading; ++visit) after = frames();
  CHECK(after >= before + kFramesWhileLoading);
  CHECK_FALSE(online(second));
  CHECK(online_game.server.thread_count() == kTwoThreads);
  // Let go, the slow level ends loading, and its player is let in.
  go.let_go();
  REQUIRE(online_game.until([&second] { return online(second); }));
  CHECK(second.network().room() != room);
}

TEST_CASE("rooms changing one saved value at the same time lose none of each other's changes") {
  Online online_game(kTwoRoomsOfOne, fixture("games/sandbox"), kTwoThreads);
  const std::string first = online_game.join().network().room();
  const std::string second = online_game.join().network().room();
  REQUIRE(first != second);
  const std::string count_visits =
      std::to_string(kVisitsPerRoom) + ".times { Save.update('visits', 0) { |visits| visits + 1 } }";
  bool other_visited = false;
  std::thread other([&] {
    other_visited =
        online_game.server.visit(second, [&](Engine& room) { room.scripts().eval(count_visits, "test.rb"); });
  });
  in_room(online_game.server, first, count_visits);
  other.join();
  CHECK(other_visited);
  CHECK(in_room(online_game.server, first, "Save['visits']") == std::to_string(2 * kVisitsPerRoom));
}

TEST_CASE("SIGTERM stops a server whose rooms run on several threads: every match ends, every thread is joined") {
  Online online_game(kTwoRoomsOfOne, fixture("games/sandbox"), kTwoThreads);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  CHECK(online_game.server.thread_count() == kTwoThreads);
  const server::StopSignals signals;
  int turns = 0;
  server::serve_until(online_game.server, [&] {
    if (++turns == kServedTurns) std::raise(SIGTERM);
    return signals.asked();
  });
  online_game.server.stop();
  CHECK(online_game.server.thread_count() == 0);
  CHECK(online_game.server.room_count() == 0);
  REQUIRE(online_game.until([&] { return offline(first) && offline(second); }));
  for (Engine* player : {&first, &second}) CHECK(ruby(*player, "$log.inspect") == "[:disconnected]");
}

TEST_CASE("Ctrl+C and SIGTERM ask a server to stop instead of ending it") {
  for (const int signal : {SIGINT, SIGTERM}) {
    const server::StopSignals signals;
    CHECK_FALSE(signals.asked());
    std::raise(signal);
    CHECK(signals.asked());
  }
}

TEST_CASE("the platformer on a dedicated server plays no hero, keeps the coins, and ends the match after a win") {
  // (Its room keeps to a test's clock, a tick a turn: the match's end is waited for in its time.)
  test::FakeClock clock(0.0, test::RealSleep::Yes);
  Online online_game(kRoomy, REDGEM_PLATFORMER_DIR, kOneThread, &clock);
  Engine& player = online_game.join();
  CHECK(ruby(player, "CoOp.instance.ghosts.size") == "0");  // none for the server
  // (The room hears of the player at its next frame, on its own thread.)
  CHECK(online_game.until([&] { return online_game.served(player, "CoOp.instance.ghosts.keys.inspect") == "[2]"; }));
  CHECK(online_game.served(player, "Scene.find('Player').get_component(Player).played?") == "false");

  ruby(player, "Network.emit(CoOp::COIN, 'Coin1')");
  REQUIRE(online_game.until([&] { return online_game.served(player, "GameManager.instance.coins") == "1"; }));
  ruby(player, "Network.emit(CoOp::WON)");
  REQUIRE(online_game.until([&] { return online_game.served(player, "GameManager.instance.won?") == "true"; }));
  CHECK(online_game.served(player, "[GameMenu.instance.open?, Time.scale].inspect") == "[false, 1.0]");
  CHECK(online_game.until_on(clock, kPastMatchOverSeconds, [&] { return offline(player); }));
  REQUIRE(online_game.until([&] { return online_game.server.room_count() == 0; }));
}

TEST_CASE("a character's animation passes through a dedicated server's room to the other players") {
  SceneDesc arena;
  test::add_swordsman(arena);
  Online online_game(kRoomy);
  Engine& first = online_game.join({}, &arena);
  Engine& second = online_game.join({}, &arena);
  // The first player's swordsman (player 2), with the same key on both.
  const std::string sync = "$hero = Scene.find('Swordsman'); $hero.add_component(NetworkSync, owner: 2)";
  ruby(first, sync);
  ruby(second, sync);
  online_game.round();
  ruby(first, "$hero.animation.play(:Attack)");
  CHECK(online_game.until([&] { return ruby(second, "$hero.animation.clip.inspect") == "\"Attack\""; }));
}

namespace {

// Every machine of a room plays `name`, its change of level over: the server's game and its players.
bool room_plays(Online& online_game, std::initializer_list<Engine*> players, const std::string& name) {
  const std::string state = "[Game.scene_name, Network.changing_level?].inspect";
  const std::string playing = "[\"" + name + "\", false]";
  for (Engine* player : players) {
    if (ruby(*player, state) != playing) return false;
  }
  return online_game.served(**players.begin(), state) == playing;
}

}  // namespace

TEST_CASE("a dedicated server changes the level of a room, its players with it, and only it can") {
  Online online_game(kRoomy);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  const std::string watch = "$changes = []; Network.on_level_ready { |name| $changes << name }";
  for (Engine* player : {&first, &second}) ruby(*player, watch);
  online_game.served(first, watch + "; $kept = 3");
  CHECK(online_game.served(first, "Game.load_scene('level2')") == "true");
  REQUIRE(online_game.until([&] { return room_plays(online_game, {&first, &second}, "level2"); }));
  for (Engine* player : {&first, &second}) {
    CHECK(ruby(*player, "[$changes, Network.online?].inspect") == "[[\"level2\"], true]");
  }
  CHECK(online_game.served(first, "[$changes, $kept, Network.players.sort].inspect") == "[[\"level2\"], 3, [2, 3]]");

  // A player can neither ask for a level nor order one as the server would.
  CHECK(ruby(first, "Game.load_scene('main')") == "false");
  ruby(first, "Network.__deliver(Network::LEVEL, [9, 'main'], :all)");
  for (int turn = 0; turn < kServedTurns; ++turn) online_game.round();
  CHECK(room_plays(online_game, {&first, &second}, "level2"));
}

TEST_CASE("a player back in its room after a drop loads the level the room changed to meanwhile") {
  Online online_game(kRoomy);
  Engine& first = online_game.join();
  const std::string room = first.network().room();
  online_game.served(first, "Network.reconnect_window = 20; Network.level_timeout = 1");
  test::Middleman network(online_game.server.port());
  REQUIRE(network.valid());
  Engine& dropping = online_game.add_player();
  const auto until = [&](const std::function<bool()>& done) {
    return online_game.until([&] {
      network.pump();
      return done();
    });
  };
  REQUIRE(ruby(dropping, "Network.join('127.0.0.1', port: " + std::to_string(network.port()) + ", room: '" + room +
                             "')") == "true");
  REQUIRE(until([&] { return online(dropping); }));
  network.block(true);
  network.cut();
  REQUIRE(until([&] { return ruby(dropping, "Network.reconnecting?") == "true"; }));
  // The room changes level without it (it is late past the timeout), and takes it back afterwards.
  CHECK(online_game.served(first, "Game.load_scene('level2')") == "true");
  REQUIRE(until([&] { return room_plays(online_game, {&first}, "level2"); }));
  network.block(false);
  REQUIRE(until([&] {
    return ruby(dropping, "[Game.scene_name, Network.changing_level?, Network.online?].inspect") ==
           "[\"level2\", false, true]";
  }));
}

TEST_CASE("a dedicated server's status port answers an HTTP GET with how busy the server is") {
  const net::TrafficTotals before = net::traffic_totals();
  Online online_game(kRoomy);
  REQUIRE(online_game.server.status_port() != 0);
  online_game.join();
  const std::string answer = online_game.ask_status(kStatusGet);
  CHECK(answer.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  const nlohmann::json status = body_of(answer);
  CHECK_FALSE(status["engine_version"].get<std::string>().empty());
  CHECK(status["uptime_seconds"].get<double>() > 0.0);
  CHECK(status["rooms"]["open"] == 1);
  CHECK(status["rooms"]["limit"] == kRoomy.max_rooms);
  CHECK(status["rooms"]["list"][0]["players"] == 1);
  CHECK(status["players"]["total"] == 1);
  CHECK(status["players"]["limit_per_room"] == kRoomy.max_players);
  const nlohmann::json& frames = status["frame_ms"];
  CHECK(frames["worst"].get<double>() >= frames["average"].get<double>());
  CHECK(frames["budget"].get<double>() > 0.0);
  CHECK(status["bytes_per_second"]["in"].get<double>() >= 0.0);
  CHECK(status["threads"]["running"] == 1);
  // (Nothing of who plays, nor of the room's code.)
  CHECK(answer.find(online_game.players[0]->network().room()) == std::string::npos);
  // The joining player's bytes were counted on their way in and out.
  CHECK(net::traffic_totals().received > before.received);
  CHECK(net::traffic_totals().sent > before.sent);
  // A Prometheus server scrapes the same port's /metrics and gets metrics text, not JSON.
  const std::string scraped = online_game.ask_status("GET /metrics HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
  CHECK(scraped.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  CHECK(scraped.find("Content-Type: text/plain; version=0.0.4") != std::string::npos);
  CHECK(scraped.find("\nredgem_rooms_open 1\n") != std::string::npos);
  CHECK(scraped.find("\nredgem_players 1\n") != std::string::npos);
  CHECK(scraped.find(online_game.players[0]->network().room()) == std::string::npos);
}

TEST_CASE("a dedicated server's status keeps the totals and peaks since it started") {
  Online online_game(kTwoRoomsOfTwo);
  Engine& first = online_game.join();
  Engine& second = online_game.join();
  // (The first room is full now, so the third player opens a second one.)
  online_game.join();
  // Nowhere for these two: the full room asked for by its code, and a room nobody has.
  Engine& too_late = online_game.knock(first.network().room());
  Engine& wrong_code = online_game.knock("ZZZZZZ");
  REQUIRE(online_game.until([&] { return offline(too_late) && offline(wrong_code); }));

  const nlohmann::json busy = body_of(online_game.ask_status(kStatusGet));
  CHECK(busy["rooms"]["open"] == 2);
  CHECK(busy["rooms"]["opened_total"] == 2);
  CHECK(busy["rooms"]["peak_open"] == 2);
  CHECK(busy["players"]["total"] == 3);
  CHECK(busy["players"]["joined_total"] == 3);
  CHECK(busy["players"]["peak_total"] == 3);
  CHECK(busy["turned_away_total"] == 2);

  // The first match ends and its room closes: the moment empties, the totals stay.
  online_game.served(first, "Game.quit");
  REQUIRE(online_game.until([&] { return offline(first) && offline(second); }));
  REQUIRE(online_game.until([&] { return online_game.server.room_count() == 1; }));
  const nlohmann::json after = body_of(online_game.ask_status(kStatusGet));
  CHECK(after["rooms"]["open"] == 1);
  CHECK(after["rooms"]["opened_total"] == 2);
  CHECK(after["rooms"]["peak_open"] == 2);
  CHECK(after["players"]["total"] == 1);
  CHECK(after["players"]["joined_total"] == 3);
  CHECK(after["players"]["peak_total"] == 3);
  CHECK(after["turned_away_total"] == 2);
}

TEST_CASE("a bare connection to a dedicated server's status port gets the document alone") {
  Online online_game(kRoomy);
  const std::string answer = online_game.ask_status("");
  REQUIRE_FALSE(answer.empty());
  CHECK(answer.back() == '\n');
  const nlohmann::json status = nlohmann::json::parse(answer);
  CHECK(status["rooms"]["open"] == 0);
  CHECK(status["rooms"]["opened_total"] == 0);
  CHECK(status["rooms"]["peak_open"] == 0);
  CHECK(status["players"]["total"] == 0);
  CHECK(status["players"]["joined_total"] == 0);
  CHECK(status["players"]["peak_total"] == 0);
  CHECK(status["turned_away_total"] == 0);
}

TEST_CASE("a dedicated server's status port lets a request that says too much go unanswered") {
  Online online_game(kRoomy);
  CHECK(online_game.ask_status(std::string(server::kMostStatusRequestBytes * 2, 'x')).empty());
  // (And it answers the next one.)
  CHECK(online_game.ask_status(kStatusGet).rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
}

TEST_CASE("a dedicated server opens a status port only when told, and only on an address in numbers") {
  server::ServerSettings settings;
  settings.game_dir = fixture("games/sandbox");
  settings.port = 0;
  std::string error;
  {
    server::GameServer quiet(settings);
    REQUIRE_MESSAGE(quiet.start(error), error);
    CHECK(quiet.status_port() == 0);
  }
  settings.status.port = 0;
  settings.status.address = "localhost";
  server::GameServer misplaced(settings);
  CHECK_FALSE(misplaced.start(error));
  CHECK(error.find("status port") != std::string::npos);
}

TEST_CASE("a dedicated server's status port listens on an IPv6 address") {
  // Whether this machine has IPv6 at all: listening on ::1 says so. Refusing ::1 as no address
  // in numbers is not that: it is the status port not taking IPv6, and fails here.
  std::string error;
  net::Socket probe = net::Socket::listen_at("::1", 0, error);
  if (!probe.valid()) {
    CHECK(error.find("not an address in numbers") == std::string::npos);
    MESSAGE("no IPv6 on this machine (" << error << "): skipped");
    return;
  }
  probe.close();
  for (const char* address : {"::1", "::"}) {
    Online online_game(kRoomy, fixture("games/sandbox"), server::processor_count(), nullptr, address);
    REQUIRE(online_game.server.status_port() != 0);
    const std::string answer = online_game.ask_status("GET /status HTTP/1.1\r\nHost: [::1]\r\n\r\n", "::1");
    CHECK(answer.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
    const nlohmann::json status = body_of(answer);
    CHECK_FALSE(status["engine_version"].get<std::string>().empty());
    CHECK(status["rooms"]["limit"] == kRoomy.max_rooms);
    CHECK(status["players"]["total"] == 0);
  }
}

TEST_CASE("a machine coming back to its held place does not take another place in its room") {
  constexpr const char* kRoomCode = "ROOM";
  constexpr const char* kSomeToken = "token";
  server::RoomSlot slot(kRoomCode);
  net::Arrival newcomer;
  REQUIRE(slot.hand(newcomer));
  CHECK(slot.places_taken() == 1);
  net::Arrival coming_back;
  coming_back.room = kRoomCode;
  coming_back.resume = kSomeToken;
  REQUIRE(slot.hand(coming_back));
  CHECK(slot.places_taken() == 1);  // (its place is counted among the players already)
}

namespace {

constexpr int kServedInputs = 60;
constexpr float kServedInputLoss = 0.1f;  // of the player's datagrams to its room
constexpr int kSettleServedRounds = 30;
// Rounds of the player's frames (of config::kDefaultFixedDeltaSeconds) for it to give up on UDP.
constexpr int kRoundsToGiveUp = static_cast<int>(net::kDatagramGiveUpSeconds / config::kDefaultFixedDeltaSeconds) + 10;
// The room's game counts each input command it is handed (with how many times), by its number.
constexpr const char* kCountInputs = R"(
$inputs = Hash.new(0)
module Network
  class << self
    alias_method :counted_keep_received_input, :keep_received_input
    def keep_received_input(peer, data)
      $inputs[data[0]] += 1
      counted_keep_received_input(peer, data)
    end
  end
end
)";

// Whether the room `player` is in reaches it over datagrams, and has taken some.
bool room_on_datagrams(Online& online_game, Engine& player) {
  bool on = false;
  const bool visited = online_game.server.visit(player.network().room(), [&on](Engine& game) {
    on = game.network().links_on_datagrams() == 1 && game.network().datagram_counts().taken > 0;
  });
  return visited && on;
}

nlohmann::json input_command(int sequence) { return nlohmann::json::array({sequence, {{"move", 1}}}); }

// Sends the room kServedInputs input commands, one a round, and lets them settle.
void send_inputs(Online& online_game, Engine& player) {
  for (int sequence = 1; sequence <= kServedInputs; ++sequence) {
    REQUIRE(player.network().send(net::kInputMessageName, input_command(sequence), net::kHostId));
    online_game.round();
  }
  for (int i = 0; i < kSettleServedRounds; ++i) online_game.round();
}

// Whether the room's game was handed every command once: "1" for each of their numbers.
std::string each_input_once(Online& online_game, Engine& player) {
  return online_game.served(player, "(1.." + std::to_string(kServedInputs) + ").map { |s| $inputs[s] }.uniq.inspect");
}

}  // namespace

TEST_CASE("a dedicated server's room and its player take to datagrams, and input commands lost on the way arrive") {
  Online online_game(kRoomy);
  Engine& player = online_game.join();
  REQUIRE(online_game.until(
      [&] { return player.network().links_on_datagrams() == 1 && room_on_datagrams(online_game, player); }));
  online_game.served(player, kCountInputs);
  player.network().impair_datagrams({kServedInputLoss, 0.0f, 0.0f, false});
  send_inputs(online_game, player);
  CHECK(each_input_once(online_game, player) == "[1]");
  CHECK(player.network().links_on_datagrams() == 1);  // (a loss that size keeps it on datagrams)
}

TEST_CASE("a player of a dedicated server whose UDP is blocked gives up on it, and its input commands go over TCP") {
  Online online_game(kRoomy);
  Engine& player = online_game.join();
  player.network().impair_datagrams({0.0f, 0.0f, 0.0f, true});
  for (int i = 0; i < kRoundsToGiveUp; ++i) online_game.round();
  CHECK(player.network().links_on_datagrams() == 0);
  online_game.served(player, kCountInputs);
  send_inputs(online_game, player);
  CHECK(each_input_once(online_game, player) == "[1]");
}
