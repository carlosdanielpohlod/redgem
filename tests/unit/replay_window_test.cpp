#include <doctest/doctest.h>

#include "net/datagram/replay_window.hpp"

using namespace redgem::net;

namespace {

constexpr std::uint64_t kFirst = 1;
constexpr std::uint64_t kAhead = 10;
constexpr std::uint64_t kFarAhead = 1000;

}  // namespace

TEST_CASE("a replay window takes each sequence once, and never sequence 0") {
  ReplayWindow window;
  CHECK_FALSE(window.fresh(0));
  CHECK(window.fresh(kFirst));
  window.mark(kFirst);
  CHECK_FALSE(window.fresh(kFirst));
  CHECK(window.newest() == kFirst);
}

TEST_CASE("a replay window takes a late sequence it never took, within the window") {
  ReplayWindow window;
  window.mark(kAhead);
  for (std::uint64_t late = kFirst; late < kAhead; ++late) CHECK(window.fresh(late));
  window.mark(kAhead - 2);
  CHECK_FALSE(window.fresh(kAhead - 2));
  CHECK(window.fresh(kAhead - 1));
  CHECK(window.newest() == kAhead);
}

TEST_CASE("a replay window drops what is older than the window, taken or not") {
  ReplayWindow window;
  window.mark(kFarAhead);
  CHECK(window.fresh(kFarAhead - (kReplayWindow - 1)));
  CHECK_FALSE(window.fresh(kFarAhead - kReplayWindow));
  CHECK_FALSE(window.fresh(kFirst));
}

TEST_CASE("a replay window remembers what it took as it moves on") {
  ReplayWindow window;
  window.mark(kAhead);
  window.mark(kAhead - 1);
  window.mark(kAhead + 1);
  CHECK_FALSE(window.fresh(kAhead));
  CHECK_FALSE(window.fresh(kAhead - 1));
  CHECK(window.fresh(kAhead - 2));
  window.mark(kAhead + kReplayWindow + 1);  // a jump past the whole window forgets what it held
  CHECK_FALSE(window.fresh(kAhead + 1));    // ... which is too old now anyway
  CHECK(window.fresh(kAhead + kReplayWindow));
}
