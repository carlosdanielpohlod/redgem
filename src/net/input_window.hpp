#pragma once

#include <cstdint>

namespace redgem::net {

// How many input commands before a machine's newest are still told apart from repeats: one older
// than that (seconds late at any rate a game sends) is let go as a repeat would be.
inline constexpr std::int64_t kInputWindow = 64;

// Which of a machine's input commands (by sequence number) arrived already, over datagrams or TCP:
// a repeat is dropped, and one older than the newest that never came (it went over TCP while newer
// ones went over datagrams) still comes in. A command with no sequence number (0 or less) is not
// told apart: the game's own checks judge it.
class InputWindow {
 public:
  // Whether a command of this sequence number is new; it is counted as arrived from now on.
  bool take(std::int64_t sequence) {
    if (sequence <= 0) return true;
    if (sequence > newest_) return move_up(sequence);
    const std::int64_t back = newest_ - sequence;
    if (back >= kInputWindow) return false;
    const std::uint64_t bit = std::uint64_t{1} << back;
    const bool fresh = (seen_ & bit) == 0;
    seen_ |= bit;
    return fresh;
  }

 private:
  bool move_up(std::int64_t sequence) {
    const std::int64_t shift = sequence - newest_;
    seen_ = shift >= kInputWindow ? 0 : seen_ << shift;
    seen_ |= 1;
    newest_ = sequence;
    return true;
  }

  std::int64_t newest_ = 0;
  std::uint64_t seen_ = 0;  // bit n: the command n before the newest arrived
};

}  // namespace redgem::net
