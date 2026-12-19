#pragma once

// A stand-in for the network between a machine and the one it calls: it takes connections on a
// port of its own and carries every byte to and from `target`, unchanged (TLS goes through it
// whole). A test cuts the connections it carries at will, as a network that fails would (with a
// reset, which both sides hear), and may keep the next calls from getting through for a while.
// It may also hold what it carries a number of its turns each way, as a network far away would,
// that hold varying chunk by chunk when told a jitter. What it carries is a stream, so nothing
// it holds is dropped or sent out of order: a chunk due sooner still waits behind one held
// longer, as it would behind a retransmission. The tests use it as a network that fails; MCP's
// game_net as the latency between its machines.

#include <algorithm>
#include <cstdint>
#include <deque>
#include <random>
#include <string>
#include <vector>

#include "net/socket/socket.hpp"

namespace redgem::net {

class Middleman {
 public:
  explicit Middleman(std::uint16_t target) : listener_(listen_here()), target_(target) {}

  bool valid() const { return listener_.valid(); }
  std::uint16_t port() const { return listener_.local_port(); }

  // One turn: new calls are taken (or hung up on, while blocked), and bytes carried both ways.
  void pump() {
    ++turn_;
    take_calls();
    for (Line& line : lines_) carry(line);
  }

  // What comes in from now on goes on `turns` of its turns later, each way.
  void delay(int turns) { delay_ = turns; }

  // The hold varies from chunk to chunk by up to `turns` either way around delay(), never below
  // no hold at all, as a real link's lag does. The variation comes from a generator of the given
  // seed, so the same seed sees the same sequence of holds; another seed, another link's.
  void jitter(int turns, std::uint32_t seed) {
    jitter_ = turns;
    random_.seed(seed);
  }

  // Every connection carried now fails at once, with a reset on both sides.
  void cut() {
    for (Line& line : lines_) {
      line.near.reset();
      line.far.reset();
    }
    lines_.clear();
  }

  // While blocked, calls are taken and hung up on at once: the other side is out of reach.
  void block(bool blocked) { blocked_ = blocked; }
  std::size_t carried() const { return lines_.size(); }
  // The bytes delivered to the target and back from it, every line together, since it was made.
  std::uint64_t bytes_to_target() const { return to_target_; }
  std::uint64_t bytes_from_target() const { return from_target_; }

  // What a wait for its next turn watches: calls coming in, and both ends of every line still
  // carrying (the far one for its call going through, either one while bytes wait for it). A line
  // one side of which is closed has nothing more to carry: its other end, hung up on, would end
  // every wait at once.
  std::vector<Watched> watched() const {
    std::vector<Watched> watched{{&listener_}};
    for (const Line& line : lines_) {
      if (!carrying(line)) continue;
      watched.push_back({&line.near, !line.to_near.empty()});
      watched.push_back({&line.far, !line.far_ready || !line.to_far.empty()});
      // (Bytes held back wait for turns, not for a socket: nothing here would tell when they are due.)
    }
    return watched;
  }

 private:
  // Bytes read, and the turn they go on at.
  struct Held {
    long due = 0;
    std::vector<std::uint8_t> bytes;
  };
  struct Line {
    Socket near, far;
    std::vector<std::uint8_t> to_far, to_near;
    bool far_ready = false;
    std::deque<Held> held_far, held_near;
    bool near_gone = false;  // the caller hung up
    bool far_gone = false;   // the target hung up
  };

  static constexpr const char* kLocalhost = "127.0.0.1";
  static constexpr std::uint32_t kSeed = 20261219;  // until jitter() is told another link's

  static bool carrying(const Line& line) { return line.near.valid() && line.far.valid(); }
  static constexpr std::size_t kReadBytes = 64 * 1024;

  void take_calls() {
    for (Socket caller; listener_.accept(caller) == IoStatus::Ok;) {
      if (blocked_) {
        caller.reset();
        continue;
      }
      std::string error;
      lines_.push_back({std::move(caller), Socket::connect_to(kLocalhost, target_, error), {}, {}, false, {}, {}});
    }
  }

  // Whether the call on to `target` is through; one refused hangs up on the caller.
  static bool through(Line& line) {
    const IoStatus status = line.far.connect_status();
    if (status == IoStatus::Closed) line.near.close();
    return status == IoStatus::Ok;
  }

  // How long what comes in now is held: delay_ turns, give or take the jitter.
  int next_delay() {
    if (jitter_ <= 0) return delay_;
    std::uniform_int_distribution<int> spread(-jitter_, jitter_);
    return std::max(0, delay_ + spread(random_));
  }

  // Reads what `from` sent (until it hung up), to go on next_delay() turns from now; what is due
  // joins `ready`, in the order it came in.
  void hold(Socket& from, std::deque<Held>& held, std::vector<std::uint8_t>& ready, bool& gone) {
    std::vector<std::uint8_t> read;
    if (!gone) gone = from.read(read, kReadBytes) == IoStatus::Closed;
    if (!read.empty()) held.push_back({turn_ + next_delay(), std::move(read)});
    for (; !held.empty() && held.front().due <= turn_; held.pop_front()) {
      ready.insert(ready.end(), held.front().bytes.begin(), held.front().bytes.end());
    }
  }

  // Sends what is due to `to`, counting into `count` what went.
  static void deliver(Socket& to, std::vector<std::uint8_t>& ready, std::uint64_t& count) {
    const std::size_t waiting = ready.size();
    to.write(ready);
    count += waiting - ready.size();
  }

  static bool drained(const std::deque<Held>& held, const std::vector<std::uint8_t>& ready) {
    return held.empty() && ready.empty();
  }

  // Whether a side hung up and all it said went on.
  static bool all_carried(bool gone, const std::deque<Held>& held, const std::vector<std::uint8_t>& ready) {
    return gone && drained(held, ready);
  }

  // Hangs up on `other` once the side that hung up first has had all it said carried to it.
  static void hang_up_when_drained(bool gone, const std::deque<Held>& held, const std::vector<std::uint8_t>& ready,
                                   Socket& other) {
    if (!all_carried(gone, held, ready)) return;
    if (other.valid()) other.close();
  }

  void carry(Line& line) {
    if (!line.far_ready) line.far_ready = through(line);
    if (!line.far_ready) return;
    hold(line.near, line.held_far, line.to_far, line.near_gone);
    hold(line.far, line.held_near, line.to_near, line.far_gone);
    deliver(line.far, line.to_far, to_target_);
    deliver(line.near, line.to_near, from_target_);
    // (What one side hung up on, the other hears hung up too, once what it said went through.)
    hang_up_when_drained(line.near_gone, line.held_far, line.to_far, line.far);
    hang_up_when_drained(line.far_gone, line.held_near, line.to_near, line.near);
  }

  // A port of this computer only, for the machine to call; not valid() when none could open.
  static Socket listen_here() {
    std::string error;
    return Socket::listen_local(0, error);
  }

  Socket listener_;
  std::uint16_t target_ = 0;
  std::vector<Line> lines_;
  bool blocked_ = false;
  long turn_ = 0;
  int delay_ = 0;
  int jitter_ = 0;
  std::mt19937 random_{kSeed};  // NOLINT(bugprone-random-generator-seed): the same link every run, on purpose
  std::uint64_t to_target_ = 0;
  std::uint64_t from_target_ = 0;
};

}  // namespace redgem::net
