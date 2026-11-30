#pragma once

#include <cstdint>

namespace redgem::net {

// How many sequence numbers behind the newest one a datagram may still arrive (late, or out of
// order) and be taken: a few frames of packets at any send rate a game uses.
inline constexpr std::uint64_t kReplayWindow = 64;

// The sequence numbers a receiver took of one channel, as far back as kReplayWindow: what lets it
// take a datagram that arrives late, never one it took already (a repeat, or a copy someone
// replays). A sequence is checked with fresh() before its datagram is opened, and marked only once
// it opened: a forged datagram never moves the window.
class ReplayWindow {
 public:
  // Whether a datagram of that sequence may be taken: never taken, and not older than the window.
  // Sequence 0 is never sent.
  bool fresh(std::uint64_t sequence) const;
  // Notes that the datagram of that sequence was taken (one that was fresh).
  void mark(std::uint64_t sequence);
  // The newest sequence taken; 0 before any.
  std::uint64_t newest() const { return newest_; }

 private:
  std::uint64_t newest_ = 0;
  // Bit n: whether newest_ - n was taken.
  std::uint64_t seen_ = 0;
};

}  // namespace redgem::net
