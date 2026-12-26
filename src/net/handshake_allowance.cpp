// How many TLS handshakes one address may start (see handshake_allowance.hpp).

#include "net/handshake_allowance.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace redgem::net {

namespace {

// The burst, of the machines one address may hold: each may connect and call once again.
constexpr double kHandshakesPerConnection = 2.0;
// And what it earns back a second, of the same number: a whole party reconnecting is through in
// a few seconds even past its burst, and a flood is held to a rate no core notices.
constexpr double kRefillShare = 8.0;

double steady_seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

HandshakeAllowance::HandshakeAllowance(int connections_per_address, Clock clock)
    : clock_(clock ? std::move(clock) : Clock(steady_seconds)) {
  size_for(connections_per_address);
}

void HandshakeAllowance::size_for(int connections_per_address) {
  const double machines = std::max(1, connections_per_address);
  burst_ = std::max(kLeastHandshakeBurst, kHandshakesPerConnection * machines);
  per_second_ = std::max(kLeastHandshakesPerSecond, machines / kRefillShare);
}

void HandshakeAllowance::reset(int connections_per_address) {
  size_for(connections_per_address);
  allowances_.clear();
}

HandshakeAllowance::Allowance& HandshakeAllowance::allowance_for(const std::string& address, double now) {
  auto allowance = allowances_.find(address);
  if (allowance != allowances_.end()) return allowance->second;
  if (allowances_.size() >= kMostHandshakeAddresses) {
    // Addresses by the thousand must not crowd out honest ones, nor grow this without end:
    // forget the longest unheard from.
    const auto oldest = std::min_element(
        allowances_.begin(), allowances_.end(),
        [](const auto& one, const auto& other) { return one.second.counted_at < other.second.counted_at; });
    allowances_.erase(oldest);
  }
  return allowances_.emplace(address, Allowance{burst_, now}).first->second;
}

bool HandshakeAllowance::may_handshake(const std::string& address) {
  const double now = clock_();
  Allowance& held = allowance_for(address, now);
  held.handshakes = std::min(burst_, held.handshakes + (now - held.counted_at) * per_second_);
  held.counted_at = now;
  if (held.handshakes < 1.0) return false;
  held.handshakes -= 1.0;
  return true;
}

}  // namespace redgem::net
