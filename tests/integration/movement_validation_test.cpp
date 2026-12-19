// Movement validation in a game: the host does not believe the moves of the others' objects past
// the game's limits, everyone sees them where the host believes them, and their owner is told.

#include <doctest/doctest.h>

#include <functional>
#include <string>
#include <vector>

#include "net/network_session.hpp"
#include "socket_rounds.hpp"
#include "test_support.hpp"

using namespace redgem::net;

namespace {

constexpr int kMaxRounds = 3000;  // of polling, each after a wait for the sockets (see socket_rounds.hpp)
constexpr float kRoundSeconds = 0.001f;
constexpr const char* kLocalhost = "127.0.0.1";
constexpr int kMover = kHostId + 1;
constexpr const char* kHero = "hero-2";
constexpr float kTeleport = 5.0f;  // meters a pose may move an object
constexpr float kFar = 80.0f;      // where a cheat puts it
constexpr float kNearby = 1.0f;    // where it goes next, a fair move from where it was put back
constexpr std::size_t kHostSeat = 0, kMoverSeat = 1, kWatcherSeat = 2, kSeats = 3;

// A host and two guests in a game, everything that happened to each, polled together.
struct Game {
  NetworkSession host, mover, watcher;
  std::vector<NetworkSession*> sessions{&host, &mover, &watcher};
  std::vector<std::vector<NetworkEvent>> events = std::vector<std::vector<NetworkEvent>>(kSeats);

  Game() {
    std::string error;
    REQUIRE_MESSAGE(host.host(0, error), error);
    for (NetworkSession* guest : {&mover, &watcher}) {
      REQUIRE_MESSAGE(guest->join(kLocalhost, host.port(), error), error);
      REQUIRE(until([guest] { return guest->state() == NetworkSession::State::Online; }));
    }
    REQUIRE(until([this] { return host.peers().size() == 2 && mover.peers().size() == 2; }));
  }

  bool until(const std::function<bool()>& done) {
    for (int round = 0; round < kMaxRounds; ++round) {
      for (std::size_t i = 0; i < sessions.size(); ++i) {
        for (NetworkEvent& event : sessions[i]->poll(kRoundSeconds)) events[i].push_back(std::move(event));
      }
      if (done()) return true;
      redgem::test::wait_for_sessions(sessions);
    }
    return false;
  }

  std::vector<NetworkEvent> heard(std::size_t seat, const char* name) const {
    std::vector<NetworkEvent> found;
    for (const NetworkEvent& event : events[seat]) {
      if (event.kind == NetworkEvent::Kind::Message && event.name == name) found.push_back(event);
    }
    return found;
  }

  // Where the last pose a seat heard put the hero, along x.
  float hero_x(std::size_t seat) const { return heard(seat, kPoseMessageName).back().data[1][0].get<float>(); }

  // The mover sends its hero's pose, and waits for the host and the watcher to hear one more.
  void move_to(float x) {
    const std::size_t before = heard(kWatcherSeat, kPoseMessageName).size();
    REQUIRE(mover.send_pose(kHero, {x, 0.0f, 0.0f}, redgem::Quat::identity()));
    REQUIRE(until([&] {
      return heard(kWatcherSeat, kPoseMessageName).size() > before &&
             heard(kHostSeat, kPoseMessageName).size() > before;
    }));
  }

  bool any(std::size_t seat, NetworkEvent::Kind kind) const {
    for (const NetworkEvent& event : events[seat]) {
      if (event.kind == kind) return true;
    }
    return false;
  }
};

MovementRules teleport_rules(int kick_after = 0) {
  MovementRules rules;
  rules.teleport_distance = kTeleport;
  rules.kick_after = kick_after;
  return rules;
}

}  // namespace

TEST_CASE("without movement validation every move is believed, as before") {
  Game game;
  CHECK_FALSE(game.host.movement_rules().enabled());
  game.move_to(0.0f);
  game.move_to(kFar);
  for (const std::size_t seat : {kHostSeat, kWatcherSeat}) CHECK(game.hero_x(seat) == doctest::Approx(kFar));
  CHECK(game.heard(kMoverSeat, kCorrectionMessageName).empty());
  CHECK(game.host.movement_violations(kMover) == 0);
}

TEST_CASE("a teleport is not believed: everyone sees the object where it was, and its machine is told") {
  Game game;
  game.host.validate_movement(teleport_rules());
  game.move_to(0.0f);
  game.move_to(kFar);
  for (const std::size_t seat : {kHostSeat, kWatcherSeat}) CHECK(game.hero_x(seat) == doctest::Approx(0.0f));
  REQUIRE(game.until([&game] { return !game.heard(kMoverSeat, kCorrectionMessageName).empty(); }));
  const NetworkEvent correction = game.heard(kMoverSeat, kCorrectionMessageName).back();
  CHECK(correction.peer == kHostId);
  CHECK(correction.data[0] == kHero);
  CHECK(correction.data[1][0].get<float>() == doctest::Approx(0.0f));
  CHECK(game.host.movement_violations(kMover) == 1);
  // Put back, the object moves on from there, and the others see it where its machine has it again.
  game.move_to(kNearby);
  for (const std::size_t seat : {kHostSeat, kWatcherSeat}) CHECK(game.hero_x(seat) == doctest::Approx(kNearby));
  game.move_to(kNearby + kNearby);
  CHECK(game.hero_x(kWatcherSeat) == doctest::Approx(kNearby + kNearby));
  CHECK(game.host.movement_violations(kMover) == 1);
}

TEST_CASE("an object the host placed is believed from there: no violation, everyone sees it there") {
  // A respawn: the host's game moves a player's hero far, on purpose (Network.teleport, which also
  // tells every machine; here the host's side alone).
  Game game;
  game.host.validate_movement(teleport_rules(1));
  game.move_to(0.0f);
  game.host.place_object(kMover, kHero, {kFar, 0.0f, 0.0f});
  // A pose its machine sent before it heard: nobody hears of it, and its machine is not put back.
  const std::size_t before = game.heard(kWatcherSeat, kPoseMessageName).size();
  REQUIRE(game.mover.send_pose(kHero, {0.0f, 0.0f, 0.0f}, redgem::Quat::identity()));
  game.move_to(kFar + kNearby);
  CHECK(game.heard(kWatcherSeat, kPoseMessageName).size() == before + 1);
  for (const std::size_t seat : {kHostSeat, kWatcherSeat}) CHECK(game.hero_x(seat) == doctest::Approx(kFar + kNearby));
  CHECK(game.heard(kMoverSeat, kCorrectionMessageName).empty());
  CHECK(game.host.movement_violations(kMover) == 0);
  CHECK_FALSE(game.any(kHostSeat, NetworkEvent::Kind::PeerLeft));  // (kick_after 1: one count would let it go)
}

TEST_CASE("without movement validation too, a placed object does not go back where it was") {
  Game game;
  game.move_to(0.0f);
  game.host.place_object(kMover, kHero, {kFar, 0.0f, 0.0f});
  const std::size_t before = game.heard(kWatcherSeat, kPoseMessageName).size();
  REQUIRE(game.mover.send_pose(kHero, {0.0f, 0.0f, 0.0f}, redgem::Quat::identity()));
  game.move_to(kFar + kNearby);
  CHECK(game.heard(kWatcherSeat, kPoseMessageName).size() == before + 1);
  for (const std::size_t seat : {kHostSeat, kWatcherSeat}) CHECK(game.hero_x(seat) == doctest::Approx(kFar + kNearby));
}

TEST_CASE("a machine past the violations the game allows is let go") {
  Game game;
  game.host.validate_movement(teleport_rules(1));
  game.move_to(0.0f);
  REQUIRE(game.mover.send_pose(kHero, {kFar, 0.0f, 0.0f}, redgem::Quat::identity()));
  REQUIRE(game.until([&game] { return game.any(kHostSeat, NetworkEvent::Kind::PeerLeft); }));
  CHECK(game.until([&game] { return game.mover.state() == NetworkSession::State::Offline; }));
  // Gone, its count is forgotten with it.
  CHECK(game.host.movement_violations(kMover) == 0);
}

TEST_CASE("a machine let go says why: in the host's log, and to the host's game") {
  // A load test lost a player on a dedicated server with nothing in the log to say why.
  const redgem::test::LogCapture log;
  Game game;
  game.host.validate_movement(teleport_rules(1));
  game.move_to(0.0f);
  REQUIRE(game.mover.send_pose(kHero, {kFar, 0.0f, 0.0f}, redgem::Quat::identity()));
  REQUIRE(game.until([&game] { return game.any(kHostSeat, NetworkEvent::Kind::PeerLeft); }));
  CHECK(log.contains("let go of machine 2: too many moves the host did not believe"));
  for (const NetworkEvent& event : game.events[kHostSeat]) {
    if (event.kind == NetworkEvent::Kind::PeerLeft) CHECK(event.name.find("movement validation") != std::string::npos);
  }
  // A machine that leaves by itself leaves with no reason.
  game.watcher.leave();
  REQUIRE(game.until([&game] { return game.host.peers().empty(); }));
  CHECK(game.events[kHostSeat].back().kind == NetworkEvent::Kind::PeerLeft);
  CHECK(game.events[kHostSeat].back().name.empty());
}

TEST_CASE("a machine let go for its moves is told why, and its game hears it as it disconnects") {
  const redgem::test::LogCapture log;
  Game game;
  game.host.validate_movement(teleport_rules(1));
  game.move_to(0.0f);
  REQUIRE(game.mover.send_pose(kHero, {kFar, 0.0f, 0.0f}, redgem::Quat::identity()));
  REQUIRE(game.until([&game] { return game.any(kMoverSeat, NetworkEvent::Kind::Disconnected); }));
  CHECK(game.mover.state() == NetworkSession::State::Offline);
  // The correction came first, then the disconnection, saying why: the same words the host logs.
  std::size_t correction_at = game.events[kMoverSeat].size();
  std::size_t disconnected_at = game.events[kMoverSeat].size();
  for (std::size_t i = 0; i < game.events[kMoverSeat].size(); ++i) {
    const NetworkEvent& event = game.events[kMoverSeat][i];
    if (event.kind == NetworkEvent::Kind::Message && event.name == kCorrectionMessageName) correction_at = i;
    if (event.kind == NetworkEvent::Kind::Disconnected) disconnected_at = i;
  }
  REQUIRE(correction_at < disconnected_at);
  const std::string why = game.events[kMoverSeat][disconnected_at].name;
  CHECK(why.find("too many moves the host did not believe") != std::string::npos);
  CHECK(why.find("movement validation") != std::string::npos);
  CHECK(log.contains("the host let this machine go: too many moves the host did not believe"));
  // The watcher stays in the game, and hears of the leaving with no reason, as before.
  REQUIRE(game.until([&game] { return game.any(kWatcherSeat, NetworkEvent::Kind::PeerLeft); }));
  CHECK(game.watcher.state() == NetworkSession::State::Online);
  for (const NetworkEvent& event : game.events[kWatcherSeat]) {
    if (event.kind == NetworkEvent::Kind::PeerLeft) CHECK(event.name.empty());
  }
}
