#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

#include "net/stun/datagram_link.hpp"

namespace redgem::net::stun {

// The most datagrams a responder reads in one poll: a flood waits for the next one rather than
// holding up the rest of the program (the relay's rooms).
inline constexpr std::size_t kMostReadsPerPoll = 64;

// How many answers one address may draw: a burst of these at once (a roomful of machines behind
// one shared address asking together), then this many a second. A probe asks a few times over
// five seconds, so an honest address never meets the limit; a flood from one address, forged or
// not, is answered at this rate and no faster, and other addresses are answered as before.
inline constexpr double kStunAnswerBurst = 32.0;
inline constexpr double kStunAnswersPerSecond = 8.0;
// The most addresses whose allowance is remembered at once: past that, the one longest unheard
// from is forgotten (its next request starts with a full burst, as a new address does).
inline constexpr std::size_t kMostStunAddresses = 1024;

// A small STUN server: answers each Binding request that arrives on `link` with the address and
// port it came from. A relay runs one on its own port number (over UDP), so games that meet there
// can learn their public address from a machine they already trust, with no third party. It keeps
// nothing between requests, its answer is barely longer than the request (40 bytes for one of at
// least 20), and it never answers toward a broadcast or multicast address: little use to whoever
// would bounce traffic off it.
class StunResponder {
 public:
  // Seconds, only ever rising: what an address's allowance refills by. The system's steady
  // clock, unless a test says the time itself.
  using Clock = std::function<double()>;

  explicit StunResponder(DatagramLink& link, Clock clock = nullptr);

  // Answers what arrived since the last poll; how many requests were answered.
  std::size_t poll();
  // Answers one arrival when it is a Binding request; whether it was. (A relay reads its port
  // itself, and hands over what is not a datagram of its own.)
  bool answer(const Datagram& arrival);

 private:
  // One address's allowance: answers left in its burst, and when it was last counted.
  struct Allowance {
    double answers = kStunAnswerBurst;
    double counted_at = 0.0;
  };
  // Whether `address` may draw one more answer now, taking it from its allowance when it may.
  bool may_answer(const std::string& address);
  Allowance& allowance_for(const std::string& address, double now);

  DatagramLink& link_;
  Clock clock_;
  std::unordered_map<std::string, Allowance> allowances_;
};

// A StunResponder on a UDP port of this machine that nothing else shares and that sends to no
// broadcast address: what redgem-relay runs beside its rooms.
class UdpStunServer {
 public:
  UdpStunServer() = default;
  UdpStunServer(const UdpStunServer&) = delete;
  UdpStunServer& operator=(const UdpStunServer&) = delete;
  UdpStunServer(UdpStunServer&&) = delete;
  UdpStunServer& operator=(UdpStunServer&&) = delete;
  ~UdpStunServer() = default;

  // Starts answering on `port` (0 for any free one); false, with `error`, when it cannot be had.
  bool open(std::uint16_t port, std::string& error);
  bool serving() const { return responder_ != nullptr; }
  std::uint16_t port() const { return datagrams_.local_port(); }
  // Answers what arrived; nothing when it is not serving.
  std::size_t poll() { return serving() ? responder_->poll() : 0; }

 private:
  Datagrams datagrams_;
  std::unique_ptr<UdpLink> link_;
  std::unique_ptr<StunResponder> responder_;
};

}  // namespace redgem::net::stun
