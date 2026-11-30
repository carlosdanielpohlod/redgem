#include "net/datagram/datagram_offer.hpp"

#include <array>

#include "core/bits.hpp"
#include "net/secure/tls_basics.hpp"

namespace redgem::net {

namespace {

constexpr const char* kOfferPersonalization = "redgem datagram offer";
constexpr std::size_t kChannelIdBytes = 4;

// The generator offers are drawn from: one per thread (a dedicated server's rooms run on several),
// seeded once; null when it could not be.
TlsRandom* offer_random() {
  thread_local TlsRandom random;
  thread_local const bool seeded = random.seed(kOfferPersonalization) == 0;
  return seeded ? &random : nullptr;
}

bool fill(TlsRandom& random, unsigned char* bytes, std::size_t count) {
  return TlsRandom::generate(&random, bytes, count) == 0;
}

std::optional<DatagramKey> new_key(TlsRandom& random) {
  DatagramKey key{};
  if (!fill(random, key.data(), key.size())) return std::nullopt;
  return key;
}

std::optional<std::uint32_t> new_channel_id(TlsRandom& random) {
  std::array<unsigned char, kChannelIdBytes> bytes{};
  if (!fill(random, bytes.data(), bytes.size())) return std::nullopt;
  std::uint32_t id = 0;
  for (const unsigned char byte : bytes) id = (id << kBitsPerByte) | byte;
  return id;
}

}  // namespace

std::optional<DatagramOffer> new_datagram_offer(bool encrypted) {
  TlsRandom* random = offer_random();
  if (random == nullptr) return std::nullopt;
  const auto channel = new_channel_id(*random);
  if (!channel) return std::nullopt;
  DatagramOffer offer;
  offer.channel = *channel;
  if (!encrypted) return offer;
  offer.to_host = new_key(*random);
  offer.to_guest = new_key(*random);
  if (!offer.to_host || !offer.to_guest) return std::nullopt;
  return offer;
}

}  // namespace redgem::net
