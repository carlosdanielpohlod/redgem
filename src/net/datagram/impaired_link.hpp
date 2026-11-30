#pragma once

#include <cstdint>
#include <optional>
#include <random>

#include "net/stun/datagram_link.hpp"

namespace redgem::net {

// What a network does to datagrams on their way: loses some, sends some twice, holds some back
// until the next has gone (out of order), or lets none through (a firewall that blocks UDP).
struct DatagramImpairment {
  float lost = 0.0f;     // share of the datagrams, 0 to 1
  float doubled = 0.0f;  // ...
  float held = 0.0f;     // ...
  bool blocked = false;
};

// A link that sends what it is given through another as an impaired network would. Its chances
// come from a generator of a fixed seed, so a test sees the same network every run.
class ImpairedLink final : public stun::DatagramLink {
 public:
  explicit ImpairedLink(stun::DatagramLink& inner) : inner_(inner) {}

  // (A datagram held back under the impairment before is lost with it.)
  void impair(const DatagramImpairment& impairment) {
    impairment_ = impairment;
    held_.reset();
  }
  bool send(const stun::Datagram& datagram) override;
  std::optional<stun::Datagram> receive() override { return inner_.receive(); }

 private:
  static constexpr std::uint32_t kSeed = 20261129;
  // Whether what has `share` of a chance happens to this datagram.
  bool happens(float share);
  // Sends the datagram held back, if any: the one after it went first.
  void send_held();

  stun::DatagramLink& inner_;
  DatagramImpairment impairment_;
  std::mt19937 random_{kSeed};  // NOLINT(bugprone-random-generator-seed): the same network every run, on purpose
  std::uniform_real_distribution<float> chance_{0.0f, 1.0f};
  std::optional<stun::Datagram> held_;
};

}  // namespace redgem::net
