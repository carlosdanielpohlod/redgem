#include "net/datagram/replay_window.hpp"

namespace redgem::net {

namespace {

constexpr std::uint64_t kNewestBit = 1;

}  // namespace

bool ReplayWindow::fresh(std::uint64_t sequence) const {
  if (sequence == 0) return false;
  if (sequence > newest_) return true;
  const std::uint64_t behind = newest_ - sequence;
  return behind < kReplayWindow && (seen_ & (kNewestBit << behind)) == 0;
}

void ReplayWindow::mark(std::uint64_t sequence) {
  if (sequence > newest_) {
    const std::uint64_t ahead = sequence - newest_;
    seen_ = ahead < kReplayWindow ? seen_ << ahead : 0;
    seen_ |= kNewestBit;
    newest_ = sequence;
    return;
  }
  seen_ |= kNewestBit << (newest_ - sequence);
}

}  // namespace redgem::net
