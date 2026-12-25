#include <doctest/doctest.h>

#include <cstddef>
#include <string>

#include "net/handshake_allowance.hpp"

using namespace redgem::net;

namespace {

// The default sizing: twice the machines one address may hold, at least the least burst, then
// the least rate a second (an eighth of the machines is less).
constexpr int kDefaultBurst = 2 * kDefaultConnectionsPerAddress;
constexpr double kOneHandshakeSeconds = 1.0 / kLeastHandshakesPerSecond;
constexpr const char* kOneAddress = "192.0.2.1";
constexpr const char* kAnotherAddress = "192.0.2.2";
// A campus behind one address: its burst and rate grow with what it may hold.
constexpr int kCampusMachines = 256;
constexpr int kCampusBurst = 2 * kCampusMachines;
constexpr double kCampusPerSecond = kCampusMachines / 8.0;

// An allowance whose time the test says itself.
struct Timed {
  double now = 0.0;
  HandshakeAllowance allowance{kDefaultConnectionsPerAddress, [this] { return now; }};

  int let_through(const std::string& address, int tries) {
    int through = 0;
    for (int i = 0; i < tries; ++i) through += allowance.may_handshake(address) ? 1 : 0;
    return through;
  }
};

std::string address_numbered(std::size_t number) { return "192.0.2." + std::to_string(number); }

}  // namespace

TEST_CASE("one address may start a burst of handshakes at once, and no more") {
  Timed timed;
  // Every machine the address may hold connecting and calling once again together is let through.
  CHECK(timed.let_through(kOneAddress, kDefaultBurst) == kDefaultBurst);
  CHECK_FALSE(timed.allowance.may_handshake(kOneAddress));
  CHECK(timed.let_through(kOneAddress, 8) == 0);
}

TEST_CASE("handshakes are earned back over time, up to the burst and no further") {
  Timed timed;
  REQUIRE(timed.let_through(kOneAddress, kDefaultBurst) == kDefaultBurst);
  timed.now += kOneHandshakeSeconds / 2.0;  // half a handshake is not one yet
  CHECK_FALSE(timed.allowance.may_handshake(kOneAddress));
  timed.now += kOneHandshakeSeconds / 2.0;
  CHECK(timed.allowance.may_handshake(kOneAddress));
  CHECK_FALSE(timed.allowance.may_handshake(kOneAddress));
  // Resting long earns the whole burst back, and not one handshake more.
  timed.now += 3600.0;
  CHECK(timed.let_through(kOneAddress, kDefaultBurst + 8) == kDefaultBurst);
}

TEST_CASE("what one address spends on handshakes is not held against another") {
  Timed timed;
  REQUIRE(timed.let_through(kOneAddress, kDefaultBurst) == kDefaultBurst);
  CHECK_FALSE(timed.allowance.may_handshake(kOneAddress));
  CHECK(timed.let_through(kAnotherAddress, kDefaultBurst) == kDefaultBurst);
  CHECK_FALSE(timed.allowance.may_handshake(kAnotherAddress));
}

TEST_CASE("an address that may hold more machines may start more handshakes") {
  double now = 0.0;
  HandshakeAllowance campus(kCampusMachines, [&now] { return now; });
  int through = 0;
  for (int i = 0; i < kCampusBurst + 8; ++i) through += campus.may_handshake(kOneAddress) ? 1 : 0;
  CHECK(through == kCampusBurst);
  now += 1.0;  // a second earns an eighth of the machines it may hold
  through = 0;
  for (int i = 0; i < static_cast<int>(kCampusPerSecond) + 8; ++i) {
    through += campus.may_handshake(kOneAddress) ? 1 : 0;
  }
  CHECK(through == static_cast<int>(kCampusPerSecond));
}

TEST_CASE("a small allowance still lets a party behind one address in together") {
  double now = 0.0;
  HandshakeAllowance small(1, [&now] { return now; });
  int through = 0;
  for (int i = 0; i < static_cast<int>(kLeastHandshakeBurst) + 8; ++i) {
    through += small.may_handshake(kOneAddress) ? 1 : 0;
  }
  CHECK(through == static_cast<int>(kLeastHandshakeBurst));
  now += 1.0;
  through = 0;
  for (int i = 0; i < static_cast<int>(kLeastHandshakesPerSecond) + 8; ++i) {
    through += small.may_handshake(kOneAddress) ? 1 : 0;
  }
  CHECK(through == static_cast<int>(kLeastHandshakesPerSecond));
}

TEST_CASE("starting over forgets what an address spent, and sizes the allowance anew") {
  Timed timed;
  REQUIRE(timed.let_through(kOneAddress, kDefaultBurst) == kDefaultBurst);
  CHECK_FALSE(timed.allowance.may_handshake(kOneAddress));
  timed.allowance.reset(kCampusMachines);
  CHECK(timed.let_through(kOneAddress, kCampusBurst) == kCampusBurst);
  CHECK_FALSE(timed.allowance.may_handshake(kOneAddress));
}

TEST_CASE("only so many addresses are remembered: the longest unheard from is forgotten") {
  Timed timed;
  // The first address spends its burst, then as many others as are remembered knock once each,
  // a moment apart, so the first is the longest unheard from.
  REQUIRE(timed.let_through(kOneAddress, kDefaultBurst) == kDefaultBurst);
  for (std::size_t i = 0; i < kMostHandshakeAddresses; ++i) {
    timed.now += kOneHandshakeSeconds;
    REQUIRE(timed.allowance.may_handshake(address_numbered(i)));
  }
  // It was forgotten to make room, so it starts over with a full burst, as a new address does;
  // one heard from lately is still remembered, down the one handshake it spent and no more.
  CHECK(timed.let_through(kOneAddress, kDefaultBurst) == kDefaultBurst);
  CHECK(timed.let_through(address_numbered(kMostHandshakeAddresses - 1), kDefaultBurst) == kDefaultBurst - 1);
}
