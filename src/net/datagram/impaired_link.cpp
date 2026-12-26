#include "net/datagram/impaired_link.hpp"

#include <algorithm>
#include <utility>

namespace redgem::net {

bool ImpairedLink::send(const stun::Datagram& datagram) {
  // (A datagram lost on the way was sent all the same, as far as its sender can tell.)
  if (impairment_.blocked || happens(impairment_.lost)) return true;
  if (!held_ && happens(impairment_.held)) {
    held_ = datagram;
    return true;
  }
  const bool sent = carry(datagram);
  if (happens(impairment_.doubled)) carry(datagram);
  send_held();
  return sent;
}

bool ImpairedLink::carry(const stun::Datagram& datagram) {
  const int delay = next_delay();
  if (delay <= 0) return inner_.send(datagram);
  waiting_.push_back({turn_ + delay, datagram});
  return true;
}

int ImpairedLink::next_delay() {
  if (impairment_.jitter_turns <= 0) return impairment_.delay_turns;
  std::uniform_int_distribution<int> spread(-impairment_.jitter_turns, impairment_.jitter_turns);
  return std::max(0, impairment_.delay_turns + spread(random_));
}

void ImpairedLink::turn() {
  ++turn_;
  // What is due goes on in the order it was sent; what a shorter hold let past a longer one
  // goes first, as datagrams on a real network do.
  for (auto waiting = waiting_.begin(); waiting != waiting_.end();) {
    if (waiting->due > turn_) {
      ++waiting;
      continue;
    }
    inner_.send(waiting->datagram);
    waiting = waiting_.erase(waiting);
  }
}

std::optional<stun::Datagram> ImpairedLink::receive() {
  if (arrived_.empty() && incoming_clean()) return inner_.receive();
  // What has arrived is taken in, lost or held as the incoming impairment says, and the first
  // of it that is due goes on: a shorter hold lets a later datagram past an earlier one, as on
  // a real network.
  while (std::optional<stun::Datagram> arrived = inner_.receive()) {
    if (incoming_.blocked || happens_incoming(incoming_.lost)) continue;
    arrived_.push_back({turn_ + next_incoming_delay(), std::move(*arrived)});
  }
  for (auto waiting = arrived_.begin(); waiting != arrived_.end(); ++waiting) {
    if (waiting->due > turn_) continue;
    stun::Datagram datagram = std::move(waiting->datagram);
    arrived_.erase(waiting);
    return datagram;
  }
  return std::nullopt;
}

bool ImpairedLink::incoming_clean() const {
  return !incoming_.blocked && incoming_.lost <= 0.0f && incoming_.delay_turns <= 0 && incoming_.jitter_turns <= 0;
}

int ImpairedLink::next_incoming_delay() {
  if (incoming_.jitter_turns <= 0) return std::max(0, incoming_.delay_turns);
  std::uniform_int_distribution<int> spread(-incoming_.jitter_turns, incoming_.jitter_turns);
  return std::max(0, incoming_.delay_turns + spread(incoming_random_));
}

bool ImpairedLink::happens(float share) { return share > 0.0f && chance_(random_) < share; }

bool ImpairedLink::happens_incoming(float share) { return share > 0.0f && chance_(incoming_random_) < share; }

void ImpairedLink::send_held() {
  if (!held_) return;
  carry(*held_);
  held_.reset();
}

}  // namespace redgem::net
