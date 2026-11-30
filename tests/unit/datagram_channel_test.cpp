#include <doctest/doctest.h>

#include <deque>
#include <string>
#include <vector>

#include "net/datagram/datagram_channel.hpp"
#include "net/wire.hpp"
#include "net/wire_codec.hpp"

using namespace redgem::net;
using stun::Datagram;

namespace {

constexpr float kFrame = 0.125f;  // a power of two: frames add up to the channel's times exactly
constexpr int kFramesToGiveUp = static_cast<int>(kDatagramGiveUpSeconds / kFrame);
constexpr int kFramesOfSilence = static_cast<int>(kDatagramSilenceSeconds / kFrame);
// Enough for a probe, its answer, and a keepalive that shows the answer was heard.
constexpr int kFramesToComeUp = static_cast<int>(2 * kKeepAliveSeconds / kFrame);
constexpr int kProbeFlood = 16;  // (four seconds of probes: a guest gives up at five)
constexpr const char* kHostAddress = "198.51.100.20";
constexpr std::uint16_t kHostPort = 7777;
constexpr const char* kGuestAddress = "203.0.113.7";
constexpr std::uint16_t kGuestPort = 54321;
constexpr const char* kMovedAddress = "203.0.113.8";
constexpr std::uint16_t kMovedPort = 40000;

class FakeLink final : public stun::DatagramLink {
 public:
  bool send(const Datagram& datagram) override {
    sent.push_back(datagram);
    return true;
  }
  std::optional<Datagram> receive() override { return std::nullopt; }

  std::vector<Datagram> take_sent() {
    std::vector<Datagram> taken;
    taken.swap(sent);
    return taken;
  }

  std::vector<Datagram> sent;
};

const std::uint8_t* data_of(const std::string& bytes) { return reinterpret_cast<const std::uint8_t*>(bytes.data()); }

// What `channel` takes of a datagram that arrived from `from`.
std::vector<std::string> arrive(DatagramChannel& channel, const Datagram& datagram, const DatagramPeer& from) {
  const auto header = datagram_header(data_of(datagram.bytes), datagram.bytes.size());
  if (!header) return {};
  return channel.take(*header, data_of(datagram.bytes), datagram.bytes.size(), from);
}

std::vector<std::uint8_t> framed(const std::string& name) {
  return wire::packed({{wire::kKind, wire::kGameMessage}, {wire::kName, name}});
}

std::string name_in(const std::string& message) {
  const auto unpacked = wire::unpacked(message);
  REQUIRE(unpacked);
  return (*unpacked)[wire::kName].get<std::string>();
}

// A host and a guest, and what each sent: delivered to the other while the network carries it.
struct Pair {
  DatagramOffer offer = *new_datagram_offer(true);
  DatagramChannel host{DatagramRole::Host, offer};
  DatagramChannel guest{DatagramRole::Guest, offer, {kHostAddress, kHostPort}};
  FakeLink host_link;
  FakeLink guest_link;
  DatagramPeer guest_at{kGuestAddress, kGuestPort};
  bool carries = true;
  std::vector<std::string> host_heard;
  std::vector<std::string> guest_heard;

  void frame() {
    host.update(kFrame);
    guest.update(kFrame);
    guest.flush(guest_link);
    for (const auto& datagram : guest_link.take_sent())
      if (carries) append(host_heard, arrive(host, datagram, guest_at));
    host.flush(host_link);
    for (const auto& datagram : host_link.take_sent())
      if (carries) append(guest_heard, arrive(guest, datagram, {kHostAddress, kHostPort}));
  }
  void frames(int count) {
    for (int i = 0; i < count; ++i) frame();
  }
  static void append(std::vector<std::string>& into, const std::vector<std::string>& messages) {
    into.insert(into.end(), messages.begin(), messages.end());
  }
};

}  // namespace

TEST_CASE("a guest and its host bring their channel up, and messages go both ways over it") {
  Pair pair;
  CHECK_FALSE(pair.host.usable());
  CHECK_FALSE(pair.guest.add(framed("$input")));  // not up yet: it goes over TCP
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.guest.usable());
  REQUIRE(pair.host.usable());
  CHECK(pair.host.peer() == pair.guest_at);
  REQUIRE(pair.guest.add(framed("$input")));
  REQUIRE(pair.host.add(framed("$input_ack")));
  pair.frame();
  REQUIRE(pair.host_heard.size() == 1);
  CHECK(name_in(pair.host_heard[0]) == "$input");
  REQUIRE(pair.guest_heard.size() == 1);
  CHECK(name_in(pair.guest_heard[0]) == "$input_ack");
}

TEST_CASE("a guest whose datagrams never come back gives up on them, and sends no more") {
  Pair pair;
  pair.carries = false;
  pair.frames(kFramesToGiveUp - 1);
  CHECK_FALSE(pair.guest.gave_up());
  pair.frame();
  CHECK(pair.guest.gave_up());
  CHECK_FALSE(pair.guest.usable());
  const long sent = pair.guest.counts().sent;
  pair.carries = true;
  pair.frames(kFramesToComeUp);
  CHECK(pair.guest.counts().sent == sent);
  CHECK_FALSE(pair.guest.usable());
}

TEST_CASE("a channel that goes silent falls back to TCP, and comes back once datagrams do") {
  Pair pair;
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.guest.usable());
  pair.carries = false;
  pair.frames(kFramesOfSilence);
  CHECK_FALSE(pair.guest.usable());
  CHECK_FALSE(pair.host.usable());
  CHECK_FALSE(pair.guest.gave_up());  // (it was up once: it keeps saying it is there)
  pair.carries = true;
  pair.frames(2 * kFramesToComeUp);
  CHECK(pair.guest.usable());
  CHECK(pair.host.usable());
}

TEST_CASE("a datagram taken once is dropped when it comes again, a late one never taken is not") {
  Pair pair;
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.guest.add(framed("late")));
  pair.guest.flush(pair.guest_link);
  const Datagram late = pair.guest_link.take_sent().back();
  REQUIRE(pair.guest.add(framed("on time")));
  pair.guest.flush(pair.guest_link);
  const Datagram on_time = pair.guest_link.take_sent().back();
  REQUIRE(arrive(pair.host, on_time, pair.guest_at).size() == 1);
  const auto taken = arrive(pair.host, late, pair.guest_at);
  REQUIRE(taken.size() == 1);
  CHECK(name_in(taken[0]) == "late");
  CHECK(arrive(pair.host, late, pair.guest_at).empty());
  CHECK(arrive(pair.host, on_time, pair.guest_at).empty());
  CHECK(pair.host.counts().repeated == 2);
}

TEST_CASE("a datagram older than the replay window is dropped, never opened") {
  Pair pair;
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.guest.add(framed("old")));
  pair.guest.flush(pair.guest_link);
  const Datagram old = pair.guest_link.take_sent().back();
  for (std::uint64_t i = 0; i < kReplayWindow; ++i) {
    REQUIRE(pair.guest.add(framed("newer")));
    pair.guest.flush(pair.guest_link);
    for (const auto& datagram : pair.guest_link.take_sent()) arrive(pair.host, datagram, pair.guest_at);
  }
  CHECK(arrive(pair.host, old, pair.guest_at).empty());
  CHECK(pair.host.counts().unchecked == 0);
  CHECK(pair.host.counts().repeated == 1);
}

TEST_CASE("every datagram a channel sends has a sequence past the last: no nonce comes twice") {
  Pair pair;
  std::vector<std::uint64_t> sequences;
  for (int i = 0; i < kFramesToGiveUp; ++i) {
    pair.guest.update(kFrame);
    pair.guest.add(framed("$input"));
    pair.guest.flush(pair.guest_link);
    for (const auto& datagram : pair.guest_link.take_sent()) {
      const auto header = datagram_header(data_of(datagram.bytes), datagram.bytes.size());
      REQUIRE(header);
      sequences.push_back(header->sequence);
      arrive(pair.host, datagram, pair.guest_at);
    }
    pair.host.flush(pair.host_link);
    for (const auto& datagram : pair.host_link.take_sent()) arrive(pair.guest, datagram, {kHostAddress, kHostPort});
  }
  REQUIRE(sequences.size() > 1);
  for (std::size_t i = 1; i < sequences.size(); ++i) CHECK(sequences[i] == sequences[i - 1] + 1);
}

TEST_CASE("a datagram of another offer does not open: a reconnect's new keys shut the old ones out") {
  Pair before;
  before.frames(kFramesToComeUp);
  Pair after;  // a new offer, as a reconnect gets
  REQUIRE(before.guest.add(framed("$input")));
  before.guest.flush(before.guest_link);
  const Datagram old = before.guest_link.take_sent().back();
  const auto header = datagram_header(data_of(old.bytes), old.bytes.size());
  REQUIRE(header);
  CHECK(after.host.take(*header, data_of(old.bytes), old.bytes.size(), after.guest_at).empty());
  CHECK(after.host.counts().unchecked == 1);
  after.host.flush(after.host_link);
  CHECK(after.host_link.sent.empty());  // nothing goes back to whoever sent it
}

TEST_CASE("a host sends nothing before a datagram of the guest checked, and nothing back to a forged one") {
  Pair pair;
  pair.host.update(kFrame);
  pair.host.flush(pair.host_link);
  CHECK(pair.host_link.sent.empty());
  std::string forged(kDatagramHeaderBytes + kHeardBytes + kDatagramTagBytes, '\0');
  forged[0] = static_cast<char>(kDatagramMagic);
  forged[kDatagramHeaderBytes - 1] = 1;  // sequence 1, channel 0
  CHECK(arrive(pair.host, {forged, kGuestAddress, kGuestPort}, pair.guest_at).empty());
  pair.host.flush(pair.host_link);
  CHECK(pair.host_link.sent.empty());
  CHECK_FALSE(pair.host.peer().known());
}

TEST_CASE("a host answers an address not shown to hear it with small answers only, a few a second") {
  Pair pair;
  for (int i = 0; i < kProbeFlood; ++i) {
    pair.guest.update(kProbeEverySeconds);
    pair.guest.flush(pair.guest_link);
  }
  const auto probes = pair.guest_link.take_sent();
  REQUIRE(probes.size() == static_cast<std::size_t>(kProbeFlood));
  for (const auto& probe : probes) arrive(pair.host, probe, pair.guest_at);
  REQUIRE_FALSE(pair.host.add(framed("$input_ack")));  // not shown to hear yet: nothing but answers
  pair.host.flush(pair.host_link);
  const auto answers = pair.host_link.take_sent();
  CHECK(answers.size() == static_cast<std::size_t>(kMostProbeAnswersPerSecond));
  CHECK(pair.host.counts().unanswered == kProbeFlood - static_cast<int>(kMostProbeAnswersPerSecond));
  for (const auto& answer : answers) CHECK(answer.bytes.size() <= probes.front().bytes.size());
}

TEST_CASE("a host follows its guest to a new address, once a datagram from there shows it hears it") {
  Pair pair;
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.host.usable());
  pair.guest_at = {kMovedAddress, kMovedPort};  // the guest's router maps its port anew
  pair.guest.update(kFrame);
  REQUIRE(pair.guest.add(framed("$input")));
  pair.guest.flush(pair.guest_link);
  for (const auto& datagram : pair.guest_link.take_sent()) arrive(pair.host, datagram, pair.guest_at);
  CHECK(pair.host.peer() == pair.guest_at);
  CHECK_FALSE(pair.host.usable());  // not until the new address shows it hears what goes there
  pair.frames(2 * kFramesToComeUp);
  CHECK(pair.host.usable());
  REQUIRE(pair.host.add(framed("$input_ack")));
  pair.host.flush(pair.host_link);
  CHECK(pair.host_link.sent.back().address == kMovedAddress);
}

TEST_CASE("a late datagram from where the guest was never moves the host back") {
  Pair pair;
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.guest.add(framed("late")));
  pair.guest.flush(pair.guest_link);
  const Datagram late = pair.guest_link.take_sent().back();
  pair.guest_at = {kMovedAddress, kMovedPort};
  pair.frames(2 * kFramesToComeUp);
  REQUIRE(pair.host.usable());
  CHECK(arrive(pair.host, late, {kGuestAddress, kGuestPort}).size() == 1);  // its messages count ...
  CHECK(pair.host.peer() == pair.guest_at);                                 // ... where it came from does not
  CHECK(pair.host.usable());
}

TEST_CASE("a plaintext channel comes up the same way") {
  Pair pair;
  pair.offer = *new_datagram_offer(false);
  pair.host = DatagramChannel(DatagramRole::Host, pair.offer);
  pair.guest = DatagramChannel(DatagramRole::Guest, pair.offer, {kHostAddress, kHostPort});
  pair.frames(kFramesToComeUp);
  CHECK(pair.guest.usable());
  CHECK(pair.host.usable());
}

constexpr float kOneSecond = 1.0f;

TEST_CASE("probes a host did not answer cost it nothing: the next second it answers again") {
  Pair pair;
  for (int i = 0; i < kProbeFlood; ++i) {
    pair.guest.update(kProbeEverySeconds);
    pair.guest.flush(pair.guest_link);
  }
  for (const auto& probe : pair.guest_link.take_sent()) arrive(pair.host, probe, pair.guest_at);
  pair.host.flush(pair.host_link);
  pair.host_link.take_sent();
  pair.host.update(kOneSecond);
  pair.guest.update(kProbeEverySeconds);
  pair.guest.flush(pair.guest_link);
  for (const auto& probe : pair.guest_link.take_sent()) arrive(pair.host, probe, pair.guest_at);
  pair.host.flush(pair.host_link);
  CHECK(pair.host_link.sent.size() == 1);
}

TEST_CASE("answers owed to where the guest was are not sent to where it went") {
  constexpr int kProbesFromBefore = 3;
  Pair pair;
  for (int i = 0; i < kProbesFromBefore; ++i) {
    pair.guest.update(kProbeEverySeconds);
    pair.guest.flush(pair.guest_link);
  }
  for (const auto& probe : pair.guest_link.take_sent()) arrive(pair.host, probe, pair.guest_at);
  pair.guest.update(kProbeEverySeconds);
  pair.guest.flush(pair.guest_link);
  arrive(pair.host, pair.guest_link.take_sent().back(), {kMovedAddress, kMovedPort});
  pair.host.flush(pair.host_link);
  REQUIRE(pair.host_link.sent.size() == 1);
  CHECK(pair.host_link.sent.back().address == kMovedAddress);
}

TEST_CASE("a frame that hitched does not take a channel off UDP") {
  constexpr float kLevelLoad = 4.0f;
  Pair pair;
  pair.frames(kFramesToComeUp);
  REQUIRE(pair.guest.usable());
  pair.guest.update(kLevelLoad);
  pair.host.update(kLevelLoad);
  CHECK(pair.guest.usable());
  CHECK(pair.host.usable());
}

TEST_CASE("a datagram of another channel is dropped, plaintext too") {
  Pair pair;
  pair.offer = *new_datagram_offer(false);
  pair.host = DatagramChannel(DatagramRole::Host, pair.offer);
  DatagramOffer other = pair.offer;
  other.channel = pair.offer.channel + 1;
  DatagramChannel stranger(DatagramRole::Guest, other, {kHostAddress, kHostPort});
  stranger.update(kProbeEverySeconds);
  stranger.flush(pair.guest_link);
  REQUIRE(pair.guest_link.sent.size() == 1);
  CHECK(arrive(pair.host, pair.guest_link.sent.back(), pair.guest_at).empty());
  CHECK(pair.host.counts().unchecked == 1);
  CHECK_FALSE(pair.host.peer().known());
}

TEST_CASE("a channel of an offer with a key one way only is never used") {
  DatagramOffer half = *new_datagram_offer(true);
  half.to_guest.reset();
  CHECK_FALSE(half.consistent());
  DatagramChannel guest(DatagramRole::Guest, half, {kHostAddress, kHostPort});
  FakeLink link;
  for (int i = 0; i < kFramesToComeUp; ++i) {
    guest.update(kFrame);
    guest.flush(link);
  }
  CHECK(link.sent.empty());
  CHECK_FALSE(guest.usable());
}
