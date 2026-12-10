// A dedicated server's one UDP port, shared by its rooms (net/datagram/shared_datagram_port.hpp):
// each datagram goes to the room whose channel it is of, and nowhere else.
#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "net/datagram/datagram_packet.hpp"
#include "net/datagram/shared_datagram_port.hpp"
#include "net/socket/socket.hpp"

using namespace redgem::net;

namespace {

constexpr const char* kLocalhost = "127.0.0.1";
constexpr std::uint32_t kFirstChannel = 0x01020304;
constexpr std::uint32_t kSecondChannel = 0x05060708;
constexpr std::uint32_t kNobodysChannel = 0x7F7F7F7F;
constexpr std::size_t kBodyBytes = 64;
constexpr std::size_t kChannelAt = 1;
constexpr std::size_t kChannelBytes = 4;
constexpr std::size_t kSequenceAt = 5;
constexpr std::size_t kSequenceBytes = 8;
constexpr int kBitsPerByte = 8;
constexpr std::uint64_t kSequence = 1;
constexpr int kTries = 500;          // of a millisecond each: loopback delivers well within
constexpr long kDroppedThere = 3;    // a channel let go, nobody's, and no datagram of a channel at all
constexpr std::size_t kBatch = 50;   // datagrams sent at once: few enough for the port's buffer
constexpr std::size_t kBatches = 6;  // past what a room keeps waiting
constexpr int kLoopbackMs = 50;

void write_big_endian(std::uint64_t value, std::string& bytes, std::size_t at, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i)
    bytes[at + count - 1 - i] = static_cast<char>((value >> (kBitsPerByte * i)) & 0xFFu);
}

// What reads as a datagram of `channel` (its header; a body that opens nowhere).
std::string datagram_of(std::uint32_t channel) {
  std::string bytes(kDatagramHeaderBytes + kBodyBytes, '\0');
  bytes[0] = static_cast<char>(kDatagramMagic);
  write_big_endian(channel, bytes, kChannelAt, kChannelBytes);
  write_big_endian(kSequence, bytes, kSequenceAt, kSequenceBytes);
  return bytes;
}

std::shared_ptr<SharedDatagramPort> open_port() {
  std::string error;
  auto port = SharedDatagramPort::open(0, error);
  REQUIRE_MESSAGE(static_cast<bool>(port), error);
  return port;
}

// A machine's own UDP port, as a player's.
Datagrams player_port() {
  std::string error;
  Datagrams datagrams = Datagrams::open_alone(0, error);
  REQUIRE_MESSAGE(datagrams.valid(), error);
  return datagrams;
}

// What `room` receives, waiting for loopback a little.
std::optional<redgem::net::stun::Datagram> received(RoomDatagrams& room) {
  for (int i = 0; i < kTries; ++i) {
    auto arrival = room.receive();
    if (arrival) return arrival;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return std::nullopt;
}

// Sends what `bytes` say from `player` to the port, and lets it arrive there.
void send_to(Datagrams& player, const SharedDatagramPort& port, const std::string& bytes) {
  REQUIRE(player.send_to(kLocalhost, port.port(), bytes));
}

}  // namespace

TEST_CASE("a shared UDP port hands each datagram to the room whose channel it is of") {
  auto port = open_port();
  auto first = SharedDatagramPort::room_of(port);
  auto second = SharedDatagramPort::room_of(port);
  REQUIRE(first->claim(kFirstChannel));
  REQUIRE(second->claim(kSecondChannel));
  CHECK_FALSE(second->claim(kFirstChannel));  // (one room's channel is nobody else's)
  Datagrams player = player_port();
  send_to(player, *port, datagram_of(kSecondChannel));
  const auto arrival = received(*second);
  REQUIRE(arrival.has_value());
  CHECK(arrival->bytes == datagram_of(kSecondChannel));
  CHECK(arrival->port == player.local_port());
  CHECK_FALSE(first->receive().has_value());
}

TEST_CASE("a shared UDP port drops what is of no room's channel, and of a channel let go") {
  auto port = open_port();
  auto room = SharedDatagramPort::room_of(port);
  REQUIRE(room->claim(kFirstChannel));
  room->release(kFirstChannel);
  Datagrams player = player_port();
  send_to(player, *port, datagram_of(kFirstChannel));
  send_to(player, *port, datagram_of(kNobodysChannel));
  send_to(player, *port, "not a datagram of any channel");
  CHECK_FALSE(received(*room).has_value());
  CHECK(port->dropped() == kDroppedThere);
}

TEST_CASE("a room's channels are let go with it, and a flood waits no more than so many") {
  auto port = open_port();
  auto gone = SharedDatagramPort::room_of(port);
  REQUIRE(gone->claim(kFirstChannel));
  gone.reset();
  auto room = SharedDatagramPort::room_of(port);
  REQUIRE(room->claim(kFirstChannel));
  Datagrams player = player_port();
  for (std::size_t batch = 0; batch < kBatches; ++batch) {
    for (std::size_t i = 0; i < kBatch; ++i) send_to(player, *port, datagram_of(kFirstChannel));
    std::this_thread::sleep_for(std::chrono::milliseconds(kLoopbackMs));  // (all of them at the port)
    port->route_waiting();  // (the room's turn is not come: they wait for it, up to so many)
  }
  std::size_t taken = 0;
  while (room->receive().has_value()) ++taken;
  CHECK(taken == kMostWaitingDatagrams);
  CHECK(port->dropped() == static_cast<long>(kBatch * kBatches - kMostWaitingDatagrams));
}
