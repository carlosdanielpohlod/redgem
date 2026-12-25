#include <doctest/doctest.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "net/network_session.hpp"
#include "socket_rounds.hpp"

using namespace redgem::net;

namespace {

constexpr int kMaxRounds = 4000;
constexpr float kRoundSeconds = 0.05f;  // what a round tells the sessions went by: probes and keepalives are due
constexpr const char* kLocalhost = "127.0.0.1";
constexpr int kFirstGuest = kHostId + 1;
constexpr int kSecondGuest = kHostId + 2;
constexpr int kManyPoses = 400;
constexpr int kManyInputs = 200;
constexpr float kPoseStepMeters = 0.25f;
constexpr int kRoundsToGiveUp = static_cast<int>(kDatagramGiveUpSeconds / kRoundSeconds) + 10;
constexpr int kSettleRounds = 20;
constexpr float kSomeLoss = 0.02f;
constexpr float kSomeHeld = 0.05f;
constexpr float kSomeDoubled = 0.05f;
constexpr float kInputLoss = 0.1f;
constexpr int kDelayTurns = 10;  // turns a far network holds a datagram
constexpr std::int64_t kAckedNumber = 9;
// Some poses are lost, and some held back come after a newer one and are dropped, on each of the
// two ways to the other guest (about 7% each): that is fine.
constexpr int kLeastPosesHeard = kManyPoses * 3 / 4;

// Sessions on this machine, and what each heard.
struct Table {
  std::vector<NetworkSession*> sessions;
  std::vector<std::vector<NetworkEvent>> events;

  void seat(NetworkSession& session) {
    sessions.push_back(&session);
    events.emplace_back();
  }

  void round() {
    for (std::size_t i = 0; i < sessions.size(); ++i) {
      for (NetworkEvent& event : sessions[i]->poll(kRoundSeconds)) events[i].push_back(std::move(event));
      sessions[i]->flush();
    }
    redgem::test::wait_for_sessions(sessions);
  }

  bool until(const std::function<bool()>& done) {
    for (int i = 0; i < kMaxRounds; ++i) {
      round();
      if (done()) return true;
    }
    return false;
  }

  void rounds(int count) {
    for (int i = 0; i < count; ++i) round();
  }

  // What seat `seat` heard of messages named `name`.
  std::vector<NetworkEvent> heard(std::size_t seat, const std::string& name) const {
    std::vector<NetworkEvent> found;
    for (const NetworkEvent& event : events[seat])
      if (event.kind == NetworkEvent::Kind::Message && event.name == name) found.push_back(event);
    return found;
  }
};

// A host and a guest in a game, plaintext (the engine's own tests of the protocol), or a second guest.
struct Game {
  NetworkSession host, guest, other;
  Table table;
  static constexpr std::size_t kHostSeat = 0, kGuestSeat = 1, kOtherSeat = 2;

  explicit Game(bool two_guests = false) {
    std::string error;
    REQUIRE_MESSAGE(host.host(0, error), error);
    table.seat(host);
    table.seat(guest);
    REQUIRE_MESSAGE(guest.join(kLocalhost, host.port(), error), error);
    REQUIRE(table.until([this] { return guest.state() == NetworkSession::State::Online; }));
    if (!two_guests) return;
    table.seat(other);
    REQUIRE_MESSAGE(other.join(kLocalhost, host.port(), error), error);
    REQUIRE(table.until([this] { return other.state() == NetworkSession::State::Online; }));
  }

  bool all_on_datagrams() const {
    const bool first = host.on_datagrams(kFirstGuest) && guest.on_datagrams(kHostId);
    return first && (table.sessions.size() < 3 || (host.on_datagrams(kSecondGuest) && other.on_datagrams(kHostId)));
  }
};

nlohmann::json input_command(int sequence) { return nlohmann::json::array({sequence, {{"move", 1}}}); }

float x_of(const NetworkEvent& pose) { return pose.data[1][0].get<float>(); }

}  // namespace

TEST_CASE("a guest and its host take to datagrams, and poses and input commands go over them") {
  Game game;
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  CHECK(game.host.links_on_datagrams() == 1);
  const long taken = game.host.datagram_counts().taken;
  REQUIRE(game.guest.send_pose("hero", {1.0f, 2.0f, 3.0f}, redgem::Quat::identity()));
  REQUIRE(game.guest.send(kInputMessageName, input_command(1), kHostId));
  REQUIRE(game.table.until([&game] {
    return !game.table.heard(Game::kHostSeat, kPoseMessageName).empty() &&
           !game.table.heard(Game::kHostSeat, kInputMessageName).empty();
  }));
  CHECK(game.host.datagram_counts().taken > taken);
  CHECK(x_of(game.table.heard(Game::kHostSeat, kPoseMessageName).back()) == doctest::Approx(1.0f));
  CHECK(game.guest.inputs_not_acked() == 1);
  // (The ack as the scripts send it: the number, bare.)
  REQUIRE(game.host.send(kInputAckMessageName, 1, kFirstGuest));
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kGuestSeat, kInputAckMessageName).empty(); }));
  CHECK(game.guest.inputs_not_acked() == 0);
}

TEST_CASE("a pose the host sends over datagrams carries the acked input number inside it") {
  Game game;
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  const long taken = game.guest.datagram_counts().taken;
  REQUIRE(game.host.send_pose("guest_hero", {2.0f, 0.0f, 0.0f}, redgem::Quat::identity(), std::nullopt, kAckedNumber));
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kGuestSeat, kPoseMessageName).empty(); }));
  CHECK(game.guest.datagram_counts().taken > taken);
  const NetworkEvent pose = game.table.heard(Game::kGuestSeat, kPoseMessageName).back();
  CHECK(x_of(pose) == doctest::Approx(2.0f));
  CHECK(pose.data.back() == kAckedNumber);
}

TEST_CASE("only the host's ack of an input command counts: another guest's is not believed") {
  Game game(true);
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  REQUIRE(game.guest.send(kInputMessageName, input_command(1), kHostId));
  game.table.round();
  REQUIRE(game.other.send(kInputAckMessageName, 1, kFirstGuest));
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kGuestSeat, kInputAckMessageName).empty(); }));
  CHECK(game.guest.inputs_not_acked() == 1);
}

TEST_CASE("a guest's last input command, lost on the way, goes again with no new one after it") {
  Game game;
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  game.guest.impair_datagrams({1.0f, 0.0f, 0.0f, false});
  REQUIRE(game.guest.send(kInputMessageName, input_command(1), kHostId));
  game.table.round();
  game.guest.impair_datagrams({});
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kHostSeat, kInputMessageName).empty(); }));
  game.table.rounds(kSettleRounds);
  CHECK(game.table.heard(Game::kHostSeat, kInputMessageName).size() == 1);  // its repeats go unheard
}

TEST_CASE("a datagram a far network holds arrives turns later, not at once") {
  Game game;
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  game.guest.impair_datagrams({0.0f, 0.0f, 0.0f, false, kDelayTurns, 0});
  REQUIRE(game.guest.send_pose("hero", {1.0f, 2.0f, 3.0f}, redgem::Quat::identity()));
  game.table.rounds(kDelayTurns / 2);
  CHECK(game.table.heard(Game::kHostSeat, kPoseMessageName).empty());
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kHostSeat, kPoseMessageName).empty(); }));
  CHECK(x_of(game.table.heard(Game::kHostSeat, kPoseMessageName).back()) == doctest::Approx(1.0f));
}

TEST_CASE("what the host sends meets each guest's own link: one guest's loss and another's lag") {
  Game game(true);
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  // The first guest's link loses everything the host sends it; the second guest's holds it.
  game.guest.impair_incoming_datagrams({1.0f, 0.0f, 0.0f, false});
  game.other.impair_incoming_datagrams({0.0f, 0.0f, 0.0f, false, kDelayTurns, 0});
  REQUIRE(game.host.send_pose("hero", {1.0f, 2.0f, 3.0f}, redgem::Quat::identity()));
  game.table.rounds(kDelayTurns / 2);
  CHECK(game.table.heard(Game::kGuestSeat, kPoseMessageName).empty());
  CHECK(game.table.heard(Game::kOtherSeat, kPoseMessageName).empty());  // held, not lost
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kOtherSeat, kPoseMessageName).empty(); }));
  CHECK(x_of(game.table.heard(Game::kOtherSeat, kPoseMessageName).back()) == doctest::Approx(1.0f));
  game.table.rounds(kSettleRounds);
  CHECK(game.table.heard(Game::kGuestSeat, kPoseMessageName).empty());
  // What goes over TCP is never dropped, lossy link or not.
  REQUIRE(game.host.send("chat", "hello", kFirstGuest));
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kGuestSeat, "chat").empty(); }));
}

TEST_CASE("with UDP blocked a guest gives up on datagrams, and nothing it sends is lost") {
  Game game;
  game.guest.impair_datagrams({0.0f, 0.0f, 0.0f, true});
  for (int i = 0; i < kRoundsToGiveUp; ++i) {
    REQUIRE(
        game.guest.send_pose("hero", {static_cast<float>(i) * kPoseStepMeters, 0.0f, 0.0f}, redgem::Quat::identity()));
    REQUIRE(game.guest.send(kInputMessageName, input_command(i + 1), kHostId));
    game.table.round();
  }
  CHECK_FALSE(game.guest.on_datagrams(kHostId));
  CHECK_FALSE(game.host.on_datagrams(kFirstGuest));
  game.table.rounds(kSettleRounds);
  CHECK(game.table.heard(Game::kHostSeat, kPoseMessageName).size() == static_cast<std::size_t>(kRoundsToGiveUp));
  CHECK(game.table.heard(Game::kHostSeat, kInputMessageName).size() == static_cast<std::size_t>(kRoundsToGiveUp));
  CHECK(game.host.datagram_counts().taken == 0);
}

TEST_CASE("through a network that loses, doubles and reorders datagrams, an object's poses never go back") {
  Game game(true);
  const DatagramImpairment rough{kSomeLoss, kSomeDoubled, kSomeHeld, false};
  for (NetworkSession* session : {&game.host, &game.guest, &game.other}) session->impair_datagrams(rough);
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  for (int i = 1; i <= kManyPoses; ++i) {
    REQUIRE(
        game.guest.send_pose("hero", {static_cast<float>(i) * kPoseStepMeters, 0.0f, 0.0f}, redgem::Quat::identity()));
    game.table.round();
  }
  game.table.rounds(kSettleRounds);
  for (const std::size_t seat : {Game::kHostSeat, Game::kOtherSeat}) {
    const auto poses = game.table.heard(seat, kPoseMessageName);
    CHECK(poses.size() > static_cast<std::size_t>(kLeastPosesHeard));
    for (std::size_t i = 1; i < poses.size(); ++i) CHECK(x_of(poses[i]) > x_of(poses[i - 1]));
  }
  CHECK(game.host.datagram_counts().repeated > 0);  // the doubled ones were dropped
}

TEST_CASE("input commands lost on the way arrive with the ones after them") {
  Game game;
  game.guest.impair_datagrams({kInputLoss, 0.0f, 0.0f, false});
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  for (int sequence = 1; sequence <= kManyInputs; ++sequence) {
    REQUIRE(game.guest.send(kInputMessageName, input_command(sequence), kHostId));
    game.table.round();
  }
  game.table.rounds(kSettleRounds);
  std::map<int, int> arrived;
  for (const NetworkEvent& input : game.table.heard(Game::kHostSeat, kInputMessageName))
    ++arrived[input.data[0].get<int>()];
  for (int sequence = 1; sequence <= kManyInputs; ++sequence) CHECK(arrived[sequence] == 1);
}

TEST_CASE("a guest whose UDP port changes is followed there, and stays on datagrams") {
  Game game;
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  game.guest.move_datagram_port();
  REQUIRE(game.guest.send_pose("hero", {7.0f, 0.0f, 0.0f}, redgem::Quat::identity()));
  game.table.rounds(kSettleRounds);
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  REQUIRE(game.host.send(kInputAckMessageName, nlohmann::json::array({1}), kFirstGuest));
  REQUIRE(game.table.until([&game] { return !game.table.heard(Game::kGuestSeat, kInputAckMessageName).empty(); }));
  CHECK(game.guest.datagram_counts().taken > 0);
}

TEST_CASE("a game told not to use datagrams sends everything over TCP") {
  NetworkSession host, guest;
  host.use_datagrams(false);
  Table table;
  table.seat(host);
  table.seat(guest);
  std::string error;
  REQUIRE(host.host(0, error));
  REQUIRE(guest.join(kLocalhost, host.port(), error));
  REQUIRE(table.until([&guest] { return guest.state() == NetworkSession::State::Online; }));
  table.rounds(kRoundsToGiveUp);
  CHECK_FALSE(guest.on_datagrams(kHostId));
  CHECK(guest.datagram_counts().sent == 0);
}

TEST_CASE("with an interest radius, a far guest is sent none of an object's poses, however rough the network") {
  Game game(true);
  game.host.set_interest_radius(10.0f);
  REQUIRE(game.table.until([&game] { return game.all_on_datagrams(); }));
  const auto heard = [&game](std::size_t seat, const char* key) {
    std::vector<NetworkEvent> poses;
    for (const NetworkEvent& event : game.table.heard(seat, kPoseMessageName)) {
      if (event.data[0] == key) poses.push_back(event);
    }
    return poses;
  };
  // Where each guest is, told until the host has both: one near the origin, one far from it.
  REQUIRE(game.table.until([&] {
    game.guest.send_pose("hero-2", {0.0f, 0.0f, 0.0f}, redgem::Quat::identity());
    game.other.send_pose("hero-3", {100.0f, 0.0f, 0.0f}, redgem::Quat::identity());
    game.table.round();
    return !heard(Game::kHostSeat, "hero-2").empty() && !heard(Game::kHostSeat, "hero-3").empty();
  }));
  game.table.rounds(kSettleRounds);
  const std::size_t far_heard = heard(Game::kOtherSeat, "hero-2").size();
  // A rough network for everyone: poses lost, doubled, held back, delayed and jittered. (A
  // delay of a few turns: far more, and most poses arrive after a newer one and are dropped
  // as stale, which is the network's doing, not the radius's.)
  const DatagramImpairment rough{kSomeLoss, kSomeDoubled, kSomeHeld, false, 3, 1};
  for (NetworkSession* session : {&game.host, &game.guest, &game.other}) session->impair_datagrams(rough);
  for (int i = 1; i <= kManyPoses; ++i) {
    REQUIRE(game.guest.send_pose("hero-2", {static_cast<float>(i) * kPoseStepMeters * 0.01f, 0.0f, 0.0f},
                                 redgem::Quat::identity()));
    game.table.round();
  }
  game.table.rounds(kSettleRounds + kDelayTurns);  // longer than any pose was held
  // The host heard a good share of them; the far guest was sent none of them at all.
  CHECK(heard(Game::kHostSeat, "hero-2").size() > static_cast<std::size_t>(kManyPoses / 2));
  CHECK(heard(Game::kOtherSeat, "hero-2").size() == far_heard);
}
