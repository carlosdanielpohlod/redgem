#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>

#include "net/connection.hpp"

namespace redgem::net {

// How many TLS handshakes one address may start: a burst of twice the machines it may hold at
// once (every one of them connecting, failing and calling again together, as after a relay or a
// server restarts), and never less than this many, then an eighth of that number a second, and
// never less than this many. A party behind one shared address joining or reconnecting together
// never meets the limit; a flood from one address is let through at this rate and no faster, so
// the key exchange and signature each handshake costs stay a small share of a core, and other
// addresses connect as before. (Raising --per-address for a campus raises this with it.)
inline constexpr double kLeastHandshakeBurst = 48.0;
inline constexpr double kLeastHandshakesPerSecond = 8.0;
// The most addresses whose allowance is remembered at once: past that, the one longest unheard
// from is forgotten (its next connection starts with a full burst, as a new address does).
inline constexpr std::size_t kMostHandshakeAddresses = 1024;

// What one address may still spend on TLS handshakes, for whoever takes connections that will
// each start one (a relay, a dedicated server's lobby, a game hosted here). A connection is
// counted as it is taken, before its handshake: one turned away here costs no key exchange at
// all, and one that connects and never speaks has still spent what it was let in for.
class HandshakeAllowance {
 public:
  // Seconds, only ever rising: what an address's allowance refills by. The system's steady
  // clock, unless a test says the time itself.
  using Clock = std::function<double()>;

  // Sized for an address that may hold `connections_per_address` machines at once.
  explicit HandshakeAllowance(int connections_per_address = kDefaultConnectionsPerAddress, Clock clock = nullptr);

  // Whether `address` may start one more handshake now, taking it from its allowance when it may.
  bool may_handshake(const std::string& address);
  // Starts over, sized for `connections_per_address`: what was remembered is forgotten, as when
  // a relay, a server or a hosted game starts listening again.
  void reset(int connections_per_address);

 private:
  // One address's allowance: handshakes left in its burst, and when it was last counted.
  struct Allowance {
    double handshakes = 0.0;
    double counted_at = 0.0;
  };
  Allowance& allowance_for(const std::string& address, double now);
  void size_for(int connections_per_address);

  Clock clock_;
  double burst_ = kLeastHandshakeBurst;
  double per_second_ = kLeastHandshakesPerSecond;
  std::unordered_map<std::string, Allowance> allowances_;
};

}  // namespace redgem::net
