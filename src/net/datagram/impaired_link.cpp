#include "net/datagram/impaired_link.hpp"

#include <algorithm>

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

bool ImpairedLink::happens(float share) { return share > 0.0f && chance_(random_) < share; }

void ImpairedLink::send_held() {
  if (!held_) return;
  carry(*held_);
  held_.reset();
}

}  // namespace redgem::net
