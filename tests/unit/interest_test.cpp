#include <doctest/doctest.h>

#include "net/interest.hpp"

using namespace redgem::net;

namespace {

constexpr int kHost = 1;
constexpr int kNear = 2;
constexpr int kFar = 3;
constexpr float kRadius = 10.0f;

}  // namespace

TEST_CASE("with no radius set, every pose goes to every machine as sent") {
  InterestFilter filter;
  filter.track(kFar, "hero", {1000.0f, 0.0f, 0.0f});
  CHECK(filter.reach(kFar, kNear, "hero", {}) == PoseReach::AsSent);
  CHECK_FALSE(filter.enabled());
}

TEST_CASE("a pose goes only to machines with an object of their own within the radius") {
  InterestFilter filter;
  filter.set_radius(kRadius);
  filter.track(kNear, "hero", {5.0f, 0.0f, 0.0f});
  filter.track(kFar, "hero", {100.0f, 0.0f, 0.0f});
  // The host's object at the origin is within the near machine's reach, not the far one's.
  CHECK(filter.reach(kNear, kHost, "lift", {}) == PoseReach::Whole);  // first told of it: whole
  CHECK(filter.reach(kFar, kHost, "lift", {}) == PoseReach::Skip);
  // Height counts: 6 across and 8 up is 10 away, just within it.
  CHECK(filter.reach(kNear, kHost, "ball", {11.0f, 8.0f, 0.0f}) == PoseReach::Whole);
  CHECK(filter.reach(kFar, kHost, "ball", {11.0f, 8.0f, 0.0f}) == PoseReach::Skip);
}

TEST_CASE("a machine with no object of its own known hears of everything") {
  InterestFilter filter;
  filter.set_radius(kRadius);
  CHECK(filter.reach(kFar, kHost, "lift", {1000.0f, 0.0f, 0.0f}) == PoseReach::AsSent);
  // Once its object is known far away, the same pose is out of its reach.
  filter.track(kFar, "hero", {});
  CHECK(filter.reach(kFar, kHost, "lift", {1000.0f, 0.0f, 0.0f}) == PoseReach::Skip);
}

TEST_CASE("leaving takes more room than entering, and coming back is told whole a few times") {
  InterestFilter filter;
  filter.set_radius(kRadius);
  filter.track(kNear, "hero", {});
  // Just past the radius, an object not yet in reach stays out.
  CHECK(filter.reach(kNear, kHost, "lift", {11.0f, 0.0f, 0.0f}) == PoseReach::Skip);
  // In reach it is told whole kWholePosesOnEntry times, then as sent.
  for (int pose = 0; pose < kWholePosesOnEntry; ++pose) {
    CHECK(filter.reach(kNear, kHost, "lift", {9.0f, 0.0f, 0.0f}) == PoseReach::Whole);
  }
  CHECK(filter.reach(kNear, kHost, "lift", {9.0f, 0.0f, 0.0f}) == PoseReach::AsSent);
  // Past the radius but within the leaving share, it is still told; past that, no more.
  CHECK(filter.reach(kNear, kHost, "lift", {12.0f, 0.0f, 0.0f}) == PoseReach::AsSent);
  CHECK(filter.reach(kNear, kHost, "lift", {13.0f, 0.0f, 0.0f}) == PoseReach::Skip);
  // Back within the leaving share alone is not back in: entering takes the radius itself.
  CHECK(filter.reach(kNear, kHost, "lift", {12.0f, 0.0f, 0.0f}) == PoseReach::Skip);
  CHECK(filter.reach(kNear, kHost, "lift", {9.0f, 0.0f, 0.0f}) == PoseReach::Whole);
}

TEST_CASE("any object of a machine's puts what is near it in that machine's reach") {
  InterestFilter filter;
  filter.set_radius(kRadius);
  filter.track(kNear, "hero", {});
  filter.track(kNear, "scout", {100.0f, 0.0f, 0.0f});
  CHECK(filter.reach(kNear, kHost, "lift", {105.0f, 0.0f, 0.0f}) == PoseReach::Whole);
  CHECK(filter.reach(kNear, kHost, "ball", {50.0f, 0.0f, 0.0f}) == PoseReach::Skip);
}

TEST_CASE("a forgotten machine starts over, and a new radius judges every reach again") {
  InterestFilter filter;
  filter.set_radius(kRadius);
  filter.track(kNear, "hero", {});
  CHECK(filter.reach(kNear, kHost, "lift", {}) == PoseReach::Whole);
  filter.forget(kNear);
  // Its objects are forgotten too: with none known, it hears of everything again.
  CHECK(filter.reach(kNear, kHost, "lift", {1000.0f, 0.0f, 0.0f}) == PoseReach::AsSent);
  // It heard the poses before as a spectator, so what changed still adds up for it.
  filter.track(kNear, "hero", {});
  CHECK(filter.reach(kNear, kHost, "lift", {}) == PoseReach::AsSent);
  filter.set_radius(kRadius);  // the same radius changes nothing
  CHECK(filter.reach(kNear, kHost, "lift", {}) == PoseReach::AsSent);
  filter.set_radius(20.0f);
  CHECK(filter.radius() == 20.0f);
  CHECK(filter.reach(kNear, kHost, "lift", {}) == PoseReach::Whole);
  filter.set_radius(0.0f);
  CHECK(filter.reach(kNear, kHost, "lift", {1000.0f, 0.0f, 0.0f}) == PoseReach::AsSent);
}
