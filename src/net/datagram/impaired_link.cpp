#include "net/datagram/impaired_link.hpp"

namespace redgem::net {

bool ImpairedLink::send(const stun::Datagram& datagram) {
  // (A datagram lost on the way was sent all the same, as far as its sender can tell.)
  if (impairment_.blocked || happens(impairment_.lost)) return true;
  if (!held_ && happens(impairment_.held)) {
    held_ = datagram;
    return true;
  }
  const bool sent = inner_.send(datagram);
  if (happens(impairment_.doubled)) inner_.send(datagram);
  send_held();
  return sent;
}

bool ImpairedLink::happens(float share) { return share > 0.0f && chance_(random_) < share; }

void ImpairedLink::send_held() {
  if (!held_) return;
  inner_.send(*held_);
  held_.reset();
}

}  // namespace redgem::net
