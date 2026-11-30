#include <doctest/doctest.h>

#include <functional>
#include <string>
#include <vector>

#include "net/network_session.hpp"
#include "net/rooms/relay_server.hpp"
#include "net/stun/stun_message.hpp"
#include "socket_rounds.hpp"

using namespace redgem::net;

namespace {

constexpr int kMaxRounds = 4000;
constexpr float kRoundSeconds = 0.05f;  // what a round tells everyone went by: probes and keepalives are due
constexpr const char* kLocalhost = "127.0.0.1";
constexpr int kGuestId = kFirstGuestId;
constexpr int kRoundsToGiveUp = static_cast<int>(kDatagramGiveUpSeconds / kRoundSeconds) + 10;
constexpr int kSettleRounds = 20;
constexpr float kPoseStepMeters = 0.25f;
constexpr std::int64_t kAckedNumber = 4;
constexpr std::size_t kMembers = 2;
constexpr std::uint32_t kNoChannel = 0x7F7F7F7F;
constexpr std::uint64_t kForgedSequence = 1;
constexpr std::size_t kForgedBodyBytes = 64;
constexpr std::size_t kChannelAt = 1;
constexpr std::size_t kChannelBytes = 4;
constexpr std::size_t kSequenceAt = 5;
constexpr std::size_t kSequenceBytes = 8;
constexpr int kBitsPerByte = 8;

// A relay, a room's opener and one guest of it, plaintext (the engine's own tests of the protocol).
struct Room {
  RelayServer relay;
  NetworkSession opener, guest;
  std::vector<NetworkSession*> sessions{&opener, &guest};
  std::vector<std::vector<NetworkEvent>> events{2};
  static constexpr std::size_t kOpenerSeat = 0, kGuestSeat = 1;

  Room() {
    std::string error;
    REQUIRE_MESSAGE(relay.start(0, error), error);
    REQUIRE(relay.answers_datagrams());
    REQUIRE_MESSAGE(opener.host_room(kLocalhost, relay.port(), error), error);
    REQUIRE(until([this] { return opener.state() == NetworkSession::State::Online; }));
    REQUIRE_MESSAGE(guest.join_room(kLocalhost, relay.port(), opener.room(), error), error);
    REQUIRE(until([this] { return guest.state() == NetworkSession::State::Online; }));
  }

  void round() {
    relay.poll(kRoundSeconds);
    for (std::size_t i = 0; i < sessions.size(); ++i) {
      for (NetworkEvent& event : sessions[i]->poll(kRoundSeconds)) events[i].push_back(std::move(event));
      sessions[i]->flush();
    }
    redgem::test::wait_for_sessions(sessions, relay.watched());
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

  bool all_on_datagrams() const {
    const bool sessions_on = opener.links_on_datagrams() == 1 && guest.links_on_datagrams() == 1;
    return sessions_on && relay.members_on_datagrams() == static_cast<int>(kMembers);
  }

  std::vector<NetworkEvent> heard(std::size_t seat, const std::string& name) const {
    std::vector<NetworkEvent> found;
    for (const NetworkEvent& event : events[seat])
      if (event.kind == NetworkEvent::Kind::Message && event.name == name) found.push_back(event);
    return found;
  }
};

nlohmann::json input_command(int sequence) { return nlohmann::json::array({sequence, {{"move", 1}}}); }

float x_of(const NetworkEvent& pose) { return pose.data[1][0].get<float>(); }

void write_big_endian(std::uint64_t value, std::string& bytes, std::size_t at, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i)
    bytes[at + count - 1 - i] = static_cast<char>((value >> (kBitsPerByte * i)) & 0xFFu);
}

// A datagram that looks like one of a channel (its magic byte, a channel id, a sequence) and is not.
std::string forged_datagram(std::uint32_t channel) {
  std::string bytes(kDatagramHeaderBytes + kForgedBodyBytes, '\0');
  bytes[0] = static_cast<char>(kDatagramMagic);
  write_big_endian(channel, bytes, kChannelAt, kChannelBytes);
  write_big_endian(kForgedSequence, bytes, kSequenceAt, kSequenceBytes);
  return bytes;
}

}  // namespace

TEST_CASE("machines in a room on a relay take to datagrams, and poses and input commands go through it") {
  Room room;
  REQUIRE(room.until([&room] { return room.all_on_datagrams(); }));
  const long taken = room.relay.datagram_counts().taken;
  REQUIRE(room.guest.send_pose("hero", {1.0f, 0.0f, 0.0f}, redgem::Quat::identity()));
  REQUIRE(room.guest.send(kInputMessageName, input_command(1), kHostId));
  REQUIRE(room.until([&room] {
    return !room.heard(Room::kOpenerSeat, kPoseMessageName).empty() &&
           !room.heard(Room::kOpenerSeat, kInputMessageName).empty();
  }));
  CHECK(room.relay.datagram_counts().taken > taken);
  CHECK(x_of(room.heard(Room::kOpenerSeat, kPoseMessageName).back()) == doctest::Approx(1.0f));
  CHECK(room.heard(Room::kOpenerSeat, kInputMessageName).back().peer == kGuestId);
  // The opener's pose of the guest's character, with the guest's last command it applied.
  REQUIRE(
      room.opener.send_pose("guest_hero", {2.0f, 0.0f, 0.0f}, redgem::Quat::identity(), std::nullopt, kAckedNumber));
  REQUIRE(room.opener.send(kInputAckMessageName, 1, kGuestId));
  REQUIRE(room.until([&room] {
    return !room.heard(Room::kGuestSeat, kPoseMessageName).empty() &&
           !room.heard(Room::kGuestSeat, kInputAckMessageName).empty();
  }));
  CHECK(room.heard(Room::kGuestSeat, kPoseMessageName).back().data.back() == kAckedNumber);
  CHECK(room.guest.inputs_not_acked() == 0);
}

TEST_CASE("an input command a guest repeats over a relay's datagrams reaches the room's game once") {
  Room room;
  // (The opener's own UDP blocked: the relay passes every repeat on to it over TCP.)
  room.opener.impair_datagrams({0.0f, 0.0f, 0.0f, true});
  REQUIRE(room.until([&room] { return room.guest.links_on_datagrams() == 1; }));
  for (int sequence = 1; sequence <= static_cast<int>(kRepeatedInputs) + 1; ++sequence) {
    REQUIRE(room.guest.send(kInputMessageName, input_command(sequence), kHostId));
    room.round();
  }
  room.rounds(kSettleRounds);
  CHECK(room.heard(Room::kOpenerSeat, kInputMessageName).size() == kRepeatedInputs + 1);
}

TEST_CASE("with UDP to the relay blocked a guest gives up on datagrams, and nothing it sends is lost") {
  Room room;
  room.guest.impair_datagrams({0.0f, 0.0f, 0.0f, true});
  for (int i = 0; i < kRoundsToGiveUp; ++i) {
    REQUIRE(
        room.guest.send_pose("hero", {static_cast<float>(i) * kPoseStepMeters, 0.0f, 0.0f}, redgem::Quat::identity()));
    REQUIRE(room.guest.send(kInputMessageName, input_command(i + 1), kHostId));
    room.round();
  }
  CHECK(room.guest.links_on_datagrams() == 0);
  room.rounds(kSettleRounds);
  CHECK(room.heard(Room::kOpenerSeat, kPoseMessageName).size() == static_cast<std::size_t>(kRoundsToGiveUp));
  CHECK(room.heard(Room::kOpenerSeat, kInputMessageName).size() == static_cast<std::size_t>(kRoundsToGiveUp));
}

TEST_CASE("a relay answers STUN on its port beside the datagrams, and drops datagrams of no channel of its own") {
  Room room;
  std::string error;
  Datagrams machine = Datagrams::open_on(0, error);
  REQUIRE_MESSAGE(machine.valid(), error);
  REQUIRE(machine.send_to(kLocalhost, room.relay.port(), forged_datagram(kNoChannel)));
  const stun::TransactionId id = stun::random_transaction_id();
  REQUIRE(machine.send_to(kLocalhost, room.relay.port(), stun::binding_request(id)));
  std::optional<stun::MappedAddress> seen;
  REQUIRE(room.until([&] {
    std::string bytes, from;
    std::uint16_t port = 0;
    while (machine.receive(bytes, from, port)) {
      seen = stun::mapped_address(bytes, id);
      CHECK(seen.has_value());  // (nothing else ever comes back)
    }
    return seen.has_value();
  }));
  CHECK(seen->port == machine.local_port());
  CHECK(room.relay.connection_count() == kMembers);
}
