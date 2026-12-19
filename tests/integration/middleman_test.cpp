// The stand-in network (net/middleman.hpp): what it holds back goes on that many turns later,
// give or take the jitter, in the order it came in; and a side that hangs up is heard hung up
// only once all it said went through.

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "net/middleman.hpp"
#include "net/socket/socket.hpp"

using namespace redgem;
using namespace redgem::net;

namespace {

constexpr int kDelayTurns = 5;
constexpr int kJitterTurns = 4;
constexpr int kChunks = 60;  // one byte a turn, enough that the jitter shows both ways
constexpr std::uint32_t kJitterSeed = 7;
constexpr int kMostTurns = 2000;
constexpr std::size_t kReadBytes = 1024;
const std::vector<std::uint8_t> kWord{'b', 'y', 'e'};

// One turn of the middleman, then a moment for what it sent to arrive.
void turn(Middleman& middleman) {
  middleman.pump();
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

// A caller through the middleman and the target's end of its call.
struct Call {
  Socket target_listener;
  Middleman middleman;
  Socket caller;
  Socket target;

  Call() : target_listener(listening()), middleman(target_listener.local_port()) {
    std::string error;
    caller = Socket::connect_to(kThisMachine, middleman.port(), error);
    for (int at = 0; at < kMostTurns && target_listener.accept(target) != IoStatus::Ok; ++at) turn(middleman);
  }

  static Socket listening() {
    std::string error;
    return Socket::listen_local(0, error);
  }
};

}  // namespace

TEST_CASE("a middleman holds what it carries, and hangs up only once that went through") {
  Call call;
  REQUIRE(call.target.valid());
  call.middleman.delay(kDelayTurns);
  std::vector<std::uint8_t> word = kWord;
  call.target.write(word);
  call.target.close();
  std::vector<std::uint8_t> heard;
  IoStatus status = IoStatus::WouldBlock;
  int turns = 0;
  for (; turns < kMostTurns && status != IoStatus::Closed; ++turns) {
    turn(call.middleman);
    status = call.caller.read(heard, kReadBytes);
    if (turns < kDelayTurns - 1) CHECK(heard.empty());
  }
  CHECK(heard == kWord);
  CHECK(status == IoStatus::Closed);
  CHECK(call.middleman.bytes_from_target() == kWord.size());
}

TEST_CASE("a middleman's jitter varies the hold either way, and nothing arrives out of order") {
  Call call;
  REQUIRE(call.target.valid());
  call.middleman.delay(kDelayTurns);
  call.middleman.jitter(kJitterTurns, kJitterSeed);
  std::vector<int> sent_at;
  std::vector<int> heard_at;
  std::vector<std::uint8_t> heard;
  int turn_no = 0;
  const auto pump = [&] {
    ++turn_no;
    turn(call.middleman);
    const std::size_t before = heard.size();
    call.target.read(heard, kReadBytes);
    for (std::size_t at = before; at < heard.size(); ++at) heard_at.push_back(turn_no);
  };
  for (int chunk = 0; chunk < kChunks; ++chunk) {
    std::vector<std::uint8_t> byte{static_cast<std::uint8_t>(chunk)};
    call.caller.write(byte);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));  // (there for the pump to read)
    pump();
    sent_at.push_back(turn_no);
  }
  for (int at = 0; at < kMostTurns && heard.size() < static_cast<std::size_t>(kChunks); ++at) pump();
  REQUIRE(heard.size() == static_cast<std::size_t>(kChunks));
  bool sooner = false;  // than the plain delay would have carried it
  bool later = false;
  for (int chunk = 0; chunk < kChunks; ++chunk) {
    CHECK(heard[static_cast<std::size_t>(chunk)] == static_cast<std::uint8_t>(chunk));
    const int held = heard_at[static_cast<std::size_t>(chunk)] - sent_at[static_cast<std::size_t>(chunk)];
    // The hold, give or take a turn for a byte the pump read a turn after it was sent.
    CHECK(held >= kDelayTurns - kJitterTurns);
    CHECK(held <= kDelayTurns + kJitterTurns + 1);
    sooner = sooner || held < kDelayTurns;
    later = later || held > kDelayTurns;
  }
  CHECK(sooner);
  CHECK(later);
  CHECK(call.middleman.bytes_to_target() == static_cast<std::uint64_t>(kChunks));
}
