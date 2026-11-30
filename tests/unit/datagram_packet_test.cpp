#include <doctest/doctest.h>

#include <set>
#include <string>
#include <vector>

#include "net/datagram/datagram_frames.hpp"
#include "net/datagram/datagram_offer.hpp"
#include "net/datagram/datagram_packet.hpp"
#include "net/wire_codec.hpp"

using namespace redgem::net;

namespace {

constexpr std::uint32_t kChannel = 0x01020304;
constexpr std::uint64_t kSequence = 7;
constexpr const char* kSaid = "a pose, say";
constexpr std::size_t kChannelAt = 1;
constexpr std::size_t kSequenceAt = 5;
constexpr int kManyOffers = 32;
constexpr std::uint8_t kFlip = 0x01;

std::vector<std::uint8_t> bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

const std::uint8_t* data_of(const std::string& datagram) {
  return reinterpret_cast<const std::uint8_t*>(datagram.data());
}

DatagramOffer offer() {
  const auto made = new_datagram_offer(true);
  REQUIRE(made);
  return *made;
}

std::string sealed(DatagramCipher& cipher, std::uint64_t sequence = kSequence, const std::string& body = kSaid) {
  const auto bytes = bytes_of(body);
  return cipher.seal({kChannel, sequence}, bytes.data(), bytes.size());
}

// What `cipher` makes of a datagram: its body, or nothing when it does not check.
std::optional<std::string> opened(const DatagramCipher& cipher, const std::string& datagram) {
  const auto header = datagram_header(data_of(datagram), datagram.size());
  if (!header) return std::nullopt;
  DatagramBody body;
  std::size_t size = 0;
  if (!cipher.open(*header, data_of(datagram), datagram.size(), body, size)) return std::nullopt;
  return std::string(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(size));
}

}  // namespace

TEST_CASE("a sealed datagram opens with its key, for its way, as it was") {
  const DatagramOffer keys = offer();
  DatagramCipher sealer(keys.to_host, Direction::ToHost);
  const DatagramCipher opener(keys.to_host, Direction::ToHost);
  const std::string datagram = sealed(sealer);
  CHECK(datagram.size() == kDatagramHeaderBytes + std::string(kSaid).size() + kDatagramTagBytes);
  const auto header = datagram_header(data_of(datagram), datagram.size());
  REQUIRE(header);
  CHECK(header->channel == kChannel);
  CHECK(header->sequence == kSequence);
  CHECK(opened(opener, datagram) == std::string(kSaid));
}

TEST_CASE("a datagram changed anywhere, its header included, does not open") {
  const DatagramOffer keys = offer();
  DatagramCipher sealer(keys.to_host, Direction::ToHost);
  const DatagramCipher opener(keys.to_host, Direction::ToHost);
  const std::string datagram = sealed(sealer);
  for (const std::size_t at : {kChannelAt, kSequenceAt + 7, kDatagramHeaderBytes, datagram.size() - 1}) {
    std::string changed = datagram;
    changed[at] = static_cast<char>(changed[at] ^ kFlip);
    CHECK_FALSE(opened(opener, changed));
  }
}

TEST_CASE("a datagram does not open with another key, nor for the other way") {
  const DatagramOffer keys = offer();
  const DatagramOffer others = offer();
  DatagramCipher sealer(keys.to_host, Direction::ToHost);
  const std::string datagram = sealed(sealer);
  CHECK_FALSE(opened(DatagramCipher(keys.to_guest, Direction::ToHost), datagram));
  CHECK_FALSE(opened(DatagramCipher(keys.to_host, Direction::ToGuest), datagram));
  CHECK_FALSE(opened(DatagramCipher(others.to_host, Direction::ToHost), datagram));
}

TEST_CASE("a cipher never seals a sequence twice, nor one before the last it sealed") {
  const DatagramOffer keys = offer();
  DatagramCipher sealer(keys.to_guest, Direction::ToGuest);
  CHECK_FALSE(sealed(sealer).empty());
  CHECK(sealed(sealer).empty());                 // the same nonce again
  CHECK(sealed(sealer, kSequence - 1).empty());  // ... or one used before it
  CHECK_FALSE(sealed(sealer, kSequence + 1).empty());
}

TEST_CASE("a cipher whose key did not take seals and opens nothing, plaintext included") {
  const DatagramOffer keys = offer();
  DatagramCipher refused = DatagramCipher::refused(Direction::ToHost);
  CHECK(refused.refused());
  CHECK(refused.encrypted());
  CHECK(sealed(refused).empty());
  DatagramCipher keyed(keys.to_host, Direction::ToHost);
  CHECK_FALSE(keyed.refused());
  CHECK_FALSE(opened(refused, sealed(keyed)));
  DatagramCipher plain(std::nullopt, Direction::ToHost);
  CHECK_FALSE(opened(refused, sealed(plain)));
}

TEST_CASE("a body longer than a datagram holds is not sealed") {
  const DatagramOffer keys = offer();
  DatagramCipher sealer(keys.to_host, Direction::ToHost);
  CHECK_FALSE(sealed(sealer, kSequence, std::string(kMaxDatagramBodyBytes, 'x')).empty());
  CHECK(sealed(sealer, kSequence + 1, std::string(kMaxDatagramBodyBytes + 1, 'x')).empty());
  CHECK(kMaxDatagramBodyBytes + kDatagramHeaderBytes + kDatagramTagBytes == kMaxDatagramBytes);
}

TEST_CASE("only datagrams of ours have a header: the magic byte, a size, a sequence past 0") {
  DatagramCipher plain(std::nullopt, Direction::ToHost);
  const std::string datagram = sealed(plain);
  CHECK_FALSE(plain.encrypted());
  CHECK(opened(DatagramCipher(std::nullopt, Direction::ToHost), datagram) == std::string(kSaid));
  std::string stun = datagram;
  stun[0] = 0x00;  // a STUN message's first byte
  CHECK_FALSE(datagram_header(data_of(stun), stun.size()));
  CHECK_FALSE(datagram_header(data_of(datagram), kDatagramHeaderBytes - 1));
  CHECK_FALSE(datagram_header(data_of(datagram), kMaxDatagramBytes + 1));
  std::string unnumbered = datagram;
  for (std::size_t at = kSequenceAt; at < kDatagramHeaderBytes; ++at) unnumbered[at] = 0;
  CHECK_FALSE(datagram_header(data_of(unnumbered), unnumbered.size()));
}

TEST_CASE("offers are never alike, nor their two keys") {
  std::set<std::uint32_t> channels;
  std::set<DatagramKey> keys;
  for (int i = 0; i < kManyOffers; ++i) {
    const DatagramOffer made = offer();
    channels.insert(made.channel);
    keys.insert(*made.to_host);
    keys.insert(*made.to_guest);
  }
  CHECK(channels.size() == static_cast<std::size_t>(kManyOffers));
  CHECK(keys.size() == static_cast<std::size_t>(2 * kManyOffers));
  const auto plain = new_datagram_offer(false);
  REQUIRE(plain);
  CHECK_FALSE(plain->to_host);
  CHECK_FALSE(plain->to_guest);
}

TEST_CASE("messages are packed into as few datagrams as they fit, in order, and come out whole") {
  DatagramPacker packer;
  const auto message = redgem::net::wire::packed({{"k", "o"}, {"d", std::string(400, 'p')}});
  for (int i = 0; i < 5; ++i) REQUIRE(packer.add(message));
  const auto bodies = packer.take();
  REQUIRE(bodies.size() == 3);  // two of ~410 bytes fit a datagram's frames, a third does not
  CHECK(packer.empty());
  std::size_t messages = 0;
  for (const auto& body : bodies) {
    const auto inside = messages_in(body.data(), body.size());
    messages += inside.size();
    for (const auto& bytes : inside)
      CHECK(redgem::net::wire::unpacked(bytes) == redgem::net::wire::unpacked(inside[0]));
  }
  CHECK(messages == 5);
}

TEST_CASE("a message longer than a datagram's frames is not packed, and frames cut short are left out") {
  DatagramPacker packer;
  CHECK_FALSE(packer.add(std::vector<std::uint8_t>(kMaxDatagramFramesBytes + 1, 0)));
  CHECK(packer.empty());
  const auto message = redgem::net::wire::packed({{"k", "i"}});
  std::vector<std::uint8_t> frames = message;
  frames.insert(frames.end(), message.begin(), message.end() - 1);  // the second is one byte short
  CHECK(messages_in(frames.data(), frames.size()).size() == 1);
}

TEST_CASE("heard is written at a body's front and read back") {
  constexpr std::uint64_t kHeard = 0x0102030405060708;
  std::vector<std::uint8_t> body;
  write_heard(kHeard, body);
  REQUIRE(body.size() == kHeardBytes);
  CHECK(read_heard(body.data()) == kHeard);
}
