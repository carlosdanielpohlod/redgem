#include <doctest/doctest.h>

#include "net/pose_baselines.hpp"
#include "net/wire.hpp"

using namespace redgem::net;

namespace {

constexpr std::uint16_t kPort = 7777;
constexpr int kGuest = 2;
constexpr std::int64_t kNumber = 41;
constexpr std::size_t kShortKeyBytes = 31;

wire::OfferedDatagrams offered() { return {*new_datagram_offer(true), kPort}; }

PoseUpdate whole_at(float x) {
  PoseUpdate update;
  update.key = "hero";
  update.position = redgem::Vec3{x, 0.0f, 0.0f};
  update.rotation = packed_rotation(redgem::Quat::identity());
  return update;
}

}  // namespace

TEST_CASE("an offer of datagrams goes over the wire whole") {
  const wire::OfferedDatagrams sent = offered();
  const nlohmann::json message = wire::datagram_offer(sent);
  REQUIRE(wire::well_formed(message));
  const wire::OfferedDatagrams heard = wire::offer_in(message);
  CHECK(heard.port == kPort);
  CHECK(heard.offer.channel == sent.offer.channel);
  CHECK(heard.offer.to_host == sent.offer.to_host);
  CHECK(heard.offer.to_guest == sent.offer.to_guest);
  const nlohmann::json plain = wire::datagram_offer({*new_datagram_offer(false), kPort});
  REQUIRE(wire::well_formed(plain));
  CHECK_FALSE(wire::offer_in(plain).offer.to_host);
}

TEST_CASE("an offer with a key one way only, a key of another length, or no port is not well formed") {
  nlohmann::json one_key = wire::datagram_offer(offered());
  one_key.erase(wire::kToGuestKey);
  CHECK_FALSE(wire::well_formed(one_key));
  nlohmann::json short_key = wire::datagram_offer(offered());
  short_key[wire::kToHostKey] = nlohmann::json::binary(std::vector<std::uint8_t>(kShortKeyBytes, 0));
  CHECK_FALSE(wire::well_formed(short_key));
  nlohmann::json no_port = wire::datagram_offer(offered());
  no_port[wire::kDatagramPort] = 0;
  CHECK_FALSE(wire::well_formed(no_port));
  nlohmann::json no_channel = wire::datagram_offer(offered());
  no_channel.erase(wire::kChannel);
  CHECK_FALSE(wire::well_formed(no_channel));
}

TEST_CASE("a pose carries its number, passed on with it; a number below 1 is not well formed") {
  const nlohmann::json pose = wire::pose_message({1, 2, 3}, kGuest, kNumber);
  REQUIRE(wire::well_formed(pose));
  CHECK(wire::pose_number_in(pose) == kNumber);
  CHECK(wire::pose_number_in(wire::passed_on(pose, kGuest)) == kNumber);
  CHECK_FALSE(wire::pose_number_in(wire::pose_message({1, 2, 3}, kGuest)));
  nlohmann::json zero = pose;
  zero[wire::kPoseNumber] = 0;
  CHECK_FALSE(wire::well_formed(zero));
}

TEST_CASE("a pose no newer than the newest taken of its object is dropped, of that object only") {
  PoseReceiver heard;
  REQUIRE(heard.take(kGuest, whole_at(1.0f), kNumber));
  CHECK(heard.stale(kGuest, "hero", kNumber));
  CHECK(heard.stale(kGuest, "hero", kNumber - 1));
  CHECK_FALSE(heard.take(kGuest, whole_at(0.5f), kNumber - 1));
  const auto newer = heard.take(kGuest, whole_at(2.0f), kNumber + 1);
  REQUIRE(newer);
  CHECK(newer->position.x == doctest::Approx(2.0f));
  CHECK_FALSE(heard.stale(kGuest, "crate", kNumber - 1));
  CHECK_FALSE(heard.stale(kGuest, "hero", 0));  // (not numbered: as it came)
  heard.forget(kGuest);
  CHECK_FALSE(heard.stale(kGuest, "hero", kNumber));  // (a machine back from a reconnect starts over)
}
