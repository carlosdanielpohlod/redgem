// The socket layer on its own (net/socket), over loopback only: connecting, accepting, partial
// reads and writes, a peer that goes away, waiting, and datagrams. Nothing here leaves this
// machine, and no test times anything: waits are bounds for a peer that never comes.

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "net/socket/socket.hpp"

using namespace redgem::net;

namespace {

constexpr const char* kLocalhost = "127.0.0.1";
constexpr int kMostRounds = 2000;        // of waiting for loopback to deliver, a bound, never a measure
constexpr float kRoundSeconds = 0.005f;  // one wait of a round
constexpr std::size_t kReadLimit = 5;    // bytes a read below may take at a time
constexpr std::size_t kPatternPeriod = 251;
constexpr std::size_t kLargeBytes = 16 * 1024 * 1024;  // more than loopback holds unread, on any system
constexpr std::size_t kDrainBytes = 64 * 1024;

std::vector<std::uint8_t> bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

std::string text_of(const std::vector<std::uint8_t>& bytes) { return {bytes.begin(), bytes.end()}; }

// The byte a large send holds at `at`: what arrives can be checked against where it belongs.
std::uint8_t pattern_byte(std::size_t at) { return static_cast<std::uint8_t>(at % kPatternPeriod); }

std::vector<std::uint8_t> pattern(std::size_t count) {
  std::vector<std::uint8_t> bytes(count);
  for (std::size_t at = 0; at < count; ++at) bytes[at] = pattern_byte(at);
  return bytes;
}

// Waits a round for `socket` (for room to send when `sending`).
void wait_round(const Socket& socket, bool sending = false) { Socket::wait({{&socket, sending}}, kRoundSeconds); }

// Two ends of one connection on this machine: `caller` connected out, `taker` was connected to.
struct Pair {
  Socket listener;
  Socket caller;
  Socket taker;

  Pair() {
    std::string error;
    listener = Socket::listen_local(0, error);
    REQUIRE_MESSAGE(listener.valid(), error);
    caller = Socket::connect_to(kLocalhost, listener.local_port(), error);
    REQUIRE_MESSAGE(caller.valid(), error);
    for (int round = 0; round < kMostRounds && !taker.valid(); ++round) {
      if (listener.accept(taker) == IoStatus::WouldBlock) wait_round(listener);
    }
    REQUIRE(taker.valid());
    IoStatus status = IoStatus::WouldBlock;
    for (int round = 0; round < kMostRounds && status == IoStatus::WouldBlock; ++round) {
      status = caller.connect_status();
      if (status == IoStatus::WouldBlock) wait_round(caller, true);
    }
    REQUIRE(status == IoStatus::Ok);
  }
};

// Sends `bytes` whole from `from`, waiting for room as a frame loop would.
void send_whole(Socket& from, std::vector<std::uint8_t> bytes) {
  for (int round = 0; round < kMostRounds && !bytes.empty(); ++round) {
    REQUIRE(from.write(bytes) != IoStatus::Closed);
    if (!bytes.empty()) wait_round(from, true);
  }
  REQUIRE(bytes.empty());
}

// Exactly `count` bytes read from `from`, however they arrive.
std::vector<std::uint8_t> read_exactly(Socket& from, std::size_t count) {
  std::vector<std::uint8_t> got;
  for (int round = 0; round < kMostRounds && got.size() < count; ++round) {
    REQUIRE(from.read(got, count - got.size()) != IoStatus::Closed);
    if (got.size() < count) wait_round(from);
  }
  REQUIRE(got.size() == count);
  return got;
}

}  // namespace

TEST_CASE("a listening socket has a port, nobody waiting yet, and an invalid socket is closed") {
  std::string error;
  Socket listener = Socket::listen_local(0, error);
  REQUIRE_MESSAGE(listener.valid(), error);
  CHECK(listener.local_port() != 0);
  Socket guest;
  CHECK(listener.accept(guest) == IoStatus::WouldBlock);
  CHECK_FALSE(guest.valid());
  CHECK(listener.peer_address().empty());

  Socket nowhere;
  std::vector<std::uint8_t> into;
  std::vector<std::uint8_t> out = bytes_of("hi");
  CHECK(nowhere.read(into, kReadLimit) == IoStatus::Closed);
  CHECK(nowhere.write(out) == IoStatus::Closed);
  CHECK(out.size() == 2);  // nothing was sent, so nothing was taken off
}

TEST_CASE("a connection refused is Closed, not WouldBlock for ever") {
  std::string error;
  Socket listener = Socket::listen_local(0, error);
  REQUIRE_MESSAGE(listener.valid(), error);
  const std::uint16_t port = listener.local_port();
  listener.close();
  Socket caller = Socket::connect_to(kLocalhost, port, error);
  REQUIRE_MESSAGE(caller.valid(), error);
  IoStatus status = IoStatus::WouldBlock;
  for (int round = 0; round < kMostRounds && status == IoStatus::WouldBlock; ++round) {
    status = caller.connect_status();
    if (status == IoStatus::WouldBlock) wait_round(caller, true);
  }
  CHECK(status == IoStatus::Closed);
}

TEST_CASE("bytes arrive as they were sent, and each end knows the other's address") {
  Pair pair;
  CHECK(pair.caller.peer_address() == kLocalhost);
  CHECK(pair.taker.peer_address() == kLocalhost);
  send_whole(pair.caller, bytes_of("hello"));
  CHECK(text_of(read_exactly(pair.taker, 5)) == "hello");
  send_whole(pair.taker, bytes_of("world!"));
  CHECK(text_of(read_exactly(pair.caller, 6)) == "world!");
}

TEST_CASE("a read takes at most its limit, and the rest waits for the next read") {
  Pair pair;
  send_whole(pair.caller, bytes_of("hello world"));
  // Wait until all of it is there to take, so a read that took more than its limit would show.
  REQUIRE(Socket::wait({{&pair.taker}}, kMostRounds * kRoundSeconds));
  std::vector<std::uint8_t> got;
  CHECK(pair.taker.read(got, kReadLimit) == IoStatus::Ok);
  CHECK(text_of(got) == "hello");
  CHECK(pair.taker.read(got, kReadLimit) == IoStatus::Ok);
  CHECK(text_of(got) == "hello worl");
  CHECK(pair.taker.read(got, kReadLimit) == IoStatus::Ok);
  CHECK(text_of(got) == "hello world");
  // Nothing more is on its way: the next read would block, and takes nothing.
  CHECK(pair.taker.read(got, kReadLimit) == IoStatus::WouldBlock);
  CHECK(text_of(got) == "hello world");
}

TEST_CASE("a write larger than the connection holds goes out in pieces, whole and in order") {
  Pair pair;
  std::vector<std::uint8_t> outgoing = pattern(kLargeBytes);
  // Nobody is reading: the write fills what loopback holds and keeps the rest, saying WouldBlock.
  IoStatus status = IoStatus::Ok;
  for (int round = 0; round < kMostRounds && status == IoStatus::Ok && !outgoing.empty(); ++round) {
    status = pair.caller.write(outgoing);
  }
  CHECK(status == IoStatus::WouldBlock);
  CHECK_FALSE(outgoing.empty());
  CHECK(outgoing.size() < kLargeBytes);  // some of it did go out

  // Now the other end reads while this end writes the rest: every byte arrives where it belongs.
  std::size_t received = 0;
  std::size_t mismatches = 0;
  for (int round = 0; round < kMostRounds && received < kLargeBytes; ++round) {
    if (!outgoing.empty()) CHECK(pair.caller.write(outgoing) != IoStatus::Closed);
    std::vector<std::uint8_t> got;
    CHECK(pair.taker.read(got, kDrainBytes) != IoStatus::Closed);
    for (const std::uint8_t byte : got) mismatches += byte == pattern_byte(received++) ? 0 : 1;
    if (got.empty()) wait_round(pair.taker);
  }
  CHECK(received == kLargeBytes);
  CHECK(mismatches == 0);
  CHECK(outgoing.empty());
}

TEST_CASE("a peer that hangs up is Closed once what it sent has been read") {
  Pair pair;
  send_whole(pair.caller, bytes_of("bye"));
  pair.caller.close();
  std::vector<std::uint8_t> got;
  IoStatus status = IoStatus::WouldBlock;
  for (int round = 0; round < kMostRounds && status != IoStatus::Closed; ++round) {
    status = pair.taker.read(got, kDrainBytes);
    if (status == IoStatus::WouldBlock) wait_round(pair.taker);
  }
  CHECK(status == IoStatus::Closed);
  CHECK(text_of(got) == "bye");  // what arrived before the goodbye is not lost with it
}

TEST_CASE("waiting ends when bytes arrive, and by its time when none do") {
  Pair pair;
  CHECK_FALSE(Socket::wait({{&pair.taker}}, kRoundSeconds));
  send_whole(pair.caller, bytes_of("x"));
  CHECK(Socket::wait({{&pair.taker}}, kMostRounds * kRoundSeconds));
  CHECK(text_of(read_exactly(pair.taker, 1)) == "x");
  // With nothing to watch, only the time ends the wait.
  CHECK_FALSE(Socket::wait({}, kRoundSeconds));
}

TEST_CASE("datagrams carry a message to a port on this machine, and say who sent it") {
  std::string error;
  Datagrams receiver = Datagrams::open_alone(0, error);
  REQUIRE_MESSAGE(receiver.valid(), error);
  Datagrams sender = Datagrams::open_alone(0, error);
  REQUIRE_MESSAGE(sender.valid(), error);
  std::string message;
  std::string from;
  std::uint16_t from_port = 0;
  CHECK_FALSE(receiver.receive(message, from, from_port));  // nothing waiting yet
  REQUIRE(sender.send_to(kLocalhost, receiver.local_port(), "anyone there?"));
  bool arrived = false;
  for (int round = 0; round < kMostRounds && !arrived; ++round) {
    arrived = receiver.receive(message, from, from_port);
    if (!arrived) Datagrams::wait({&receiver}, kRoundSeconds);
  }
  REQUIRE(arrived);
  CHECK(message == "anyone there?");
  CHECK(from == kLocalhost);
  CHECK(from_port == sender.local_port());
  CHECK_FALSE(receiver.receive(message, from, from_port));  // and nothing after it
}
