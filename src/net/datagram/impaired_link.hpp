#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <random>

#include "net/stun/datagram_link.hpp"

namespace redgem::net {

// What a network does to datagrams on their way: loses some, sends some twice, holds some back
// until the next has gone (out of order), holds every one some turns (a network far away, its
// hold varying turn by turn), or lets none through (a firewall that blocks UDP).
struct DatagramImpairment {
  float lost = 0.0f;     // share of the datagrams, 0 to 1
  float doubled = 0.0f;  // ...
  float held = 0.0f;     // ...
  bool blocked = false;
  int delay_turns = 0;   // turns every datagram is held, as a far network holds it
  int jitter_turns = 0;  // how far that hold varies either way, datagram by datagram
};

// A link that sends what it is given through another as an impaired network would, and takes
// what arrives through it the same way when told to (impair_incoming): what a guest's link does
// to the datagrams the host sends it, each guest's link its own. Its chances come from
// generators of fixed seeds, so a test sees the same network every run.
class ImpairedLink final : public stun::DatagramLink {
 public:
  explicit ImpairedLink(stun::DatagramLink& inner) : inner_(inner) {}

  // (A datagram held back under the impairment before is lost with it.)
  void impair(const DatagramImpairment& impairment) {
    impairment_ = impairment;
    held_.reset();
    waiting_.clear();
  }
  bool send(const stun::Datagram& datagram) override;
  // What the network does to the datagrams that arrive through it: some lost, every one held
  // the delay (varying by the jitter), or none getting through. (Doubling and holding one back
  // for the next are the sending side's alone.) What it held back before is lost with it.
  void impair_incoming(const DatagramImpairment& impairment) {
    incoming_ = impairment;
    arrived_.clear();
  }
  // One turn of the machine that sends through it: what the delay held and is due goes on, and
  // what the incoming delay held is due to be taken.
  void turn();
  std::optional<stun::Datagram> receive() override;

 private:
  static constexpr std::uint32_t kSeed = 20261129;
  static constexpr std::uint32_t kIncomingSeed = 20261130;  // its own, so the ways do not mirror
  // A datagram the delay holds, and the turn it goes on at.
  struct Waiting {
    long due = 0;
    stun::Datagram datagram;
  };
  // Whether what has `share` of a chance happens to this datagram, going out or coming in.
  bool happens(float share);
  bool happens_incoming(float share);
  // Whether nothing is done to what arrives, so it is taken as it comes.
  bool incoming_clean() const;
  // Takes in what has arrived, lost or held as the incoming impairment says.
  void take_in_arrivals();
  // Sends the datagram held back, if any: the one after it went first.
  void send_held();
  // Sends one datagram on, or holds it for the delay: true when it went or is held, as its
  // sender can tell either way.
  bool carry(const stun::Datagram& datagram);
  // How long what is sent now is held: delay_turns, give or take the jitter, never below none.
  int next_delay();
  int next_incoming_delay();

  stun::DatagramLink& inner_;
  DatagramImpairment impairment_;
  DatagramImpairment incoming_;
  std::mt19937 random_{kSeed};  // NOLINT(bugprone-random-generator-seed): the same network every run, on purpose
  std::mt19937 incoming_random_{kIncomingSeed};  // NOLINT(bugprone-random-generator-seed): as above
  std::uniform_real_distribution<float> chance_{0.0f, 1.0f};
  std::optional<stun::Datagram> held_;
  std::deque<Waiting> waiting_;  // held on the way out, and the turn each goes on at
  std::deque<Waiting> arrived_;  // held on the way in, and the turn each may be taken at
  long turn_ = 0;
};

}  // namespace redgem::net
