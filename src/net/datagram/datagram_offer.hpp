#pragma once

#include <cstdint>
#include <optional>

#include "net/datagram/datagram_packet.hpp"

namespace redgem::net {

// What the machine a link's datagrams go through (a host, a relay, a dedicated server) gives the
// other end over the link's TLS connection, for its unreliable channel: the channel's id, which
// every datagram of it carries, and a key for each way. A link that reconnects gets a new one.
struct DatagramOffer {
  std::uint32_t channel = 0;
  std::optional<DatagramKey> to_host;  // none: plaintext (the engine's own tests of the protocol)
  std::optional<DatagramKey> to_guest;

  // Whether it is plaintext both ways or encrypted both ways: a channel takes no other.
  bool consistent() const { return to_host.has_value() == to_guest.has_value(); }
};

// A new offer: a random channel id, and, when `encrypted`, two random keys. Nothing when no
// randomness could be had.
std::optional<DatagramOffer> new_datagram_offer(bool encrypted);

}  // namespace redgem::net
