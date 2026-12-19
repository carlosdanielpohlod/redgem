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
constexpr int kChunks = 40;  // one byte at a time, enough that the jitter shows both ways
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
  std::vector<std::uint8_t> heard;
  bool sooner = false;  // than the plain delay would have carried it
  bool later = false;
  // One byte at a time, so its hold is its own: nothing ahead of it to wait behind, and no
  // other byte for a slow machine to read it together with.
  for (int chunk = 0; chunk < kChunks; ++chunk) {
    std::vector<std::uint8_t> byte{static_cast<std::uint8_t>(chunk)};
    call.caller.write(byte);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));  // (there for the pump to read)
    int pumps = 0;
    for (; pumps < kMostTurns && heard.size() == static_cast<std::size_t>(chunk); ++pumps) {
      turn(call.middleman);
      call.target.read(heard, kReadBytes);
    }
    REQUIRE(heard.size() == static_cast<std::size_t>(chunk) + 1);
    CHECK(heard.back() == static_cast<std::uint8_t>(chunk));
    const int held = pumps - 1;  // the pump that read it, then the hold's turns
    // The hold, give or take a turn or two for a slow machine reading a byte late, either side.
    CHECK(held >= kDelayTurns - kJitterTurns);
    CHECK(held <= kDelayTurns + kJitterTurns + 2);
    sooner = sooner || held < kDelayTurns;
    later = later || held > kDelayTurns;
  }
  CHECK(sooner);
  CHECK(later);
  CHECK(call.middleman.bytes_to_target() == static_cast<std::uint64_t>(kChunks));
}
