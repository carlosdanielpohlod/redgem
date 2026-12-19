// Socket: what travels over a connection once it is made, and waiting for more of it.

#include "net/socket/socket.hpp"

#include <algorithm>
#include <cmath>

#include "net/frame_buffer.hpp"
#include "net/socket/socket_native.hpp"

namespace redgem::net {

namespace {

using namespace os;

constexpr std::size_t kReadChunkBytes = 16 * 1024;
// The most one send is asked to take at once. A send's length is an int on every system, so a
// longer buffer must go out in pieces anyway; and a system asked for a whole large buffer at
// once may refuse it for want of room where smaller offers go out in pieces, as they should.
constexpr std::size_t kMostBytesSentAtOnce = 256 * 1024;
constexpr float kMillisecondsPerSecond = 1000.0f;

// Appends what one call takes from a connection to `into`, `most` bytes at most. How many bytes
// that was: 0 when the other side hung up, negative when nothing came (see would_block).
std::ptrdiff_t read_chunk(NativeSocket socket, std::vector<std::uint8_t>& into, std::size_t most) {
  char chunk[kReadChunkBytes];
  const auto count = recv(socket, chunk, static_cast<int>(std::min(most, sizeof(chunk))), 0);
  if (count > 0) into.insert(into.end(), chunk, chunk + count);
  return static_cast<std::ptrdiff_t>(count);
}

IoStatus read_so_far(std::size_t got) { return got > 0 ? IoStatus::Ok : IoStatus::WouldBlock; }

// What a call that took nothing means: nothing more waiting right now, or a connection gone wrong.
IoStatus nothing_more(std::size_t got) { return would_block() ? read_so_far(got) : IoStatus::Closed; }

// Whether a wait of that length sleeps at all (one of no length, or of none that is a number, does not).
bool lasts(float seconds) { return seconds > 0.0f; }

bool watches_socket(const Watched& watched) { return watched.socket != nullptr && watched.socket->valid(); }
bool watches_datagrams(const Watched& watched) { return watched.datagrams != nullptr && watched.datagrams->valid(); }
bool can_be_watched(const Watched& watched) { return watches_socket(watched) || watches_datagrams(watched); }

// What the system is asked to watch a socket for.
short events_of(const Watched& watched) {
  return watched.sending ? static_cast<short>(kArrivals | kRoomToSend) : kArrivals;
}

// Whether `bytes` holds far more memory than what is left in it uses, as a receive buffer
// reckons it (see kShrinkRatio in frame_buffer.hpp).
bool holds_far_more_than_it_keeps(const std::vector<std::uint8_t>& bytes) {
  return bytes.capacity() > kRetainedFrameBytes && bytes.size() * kShrinkRatio < bytes.capacity();
}

// Forgets the first `sent` bytes of `bytes`, once, however many sends they took: erasing them
// send by send copied what was left every time. Memory a large send took is given back as a
// receive buffer gives its back, down to kRetainedFrameBytes, so a connection that once sent
// something large does not keep that room for good.
void forget_sent(std::vector<std::uint8_t>& bytes, std::size_t sent) {
  bytes.erase(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(sent));
  if (!holds_far_more_than_it_keeps(bytes)) return;
  std::vector<std::uint8_t> kept;
  kept.reserve(std::max(kRetainedFrameBytes, bytes.size()));
  kept.assign(bytes.begin(), bytes.end());
  bytes.swap(kept);
}

}  // namespace

int wait_milliseconds(float seconds) {
  if (!lasts(seconds)) return 0;
  return static_cast<int>(std::ceil(std::min(seconds, kLongestWaitSeconds) * kMillisecondsPerSecond));
}

IoStatus Socket::read(std::vector<std::uint8_t>& into, std::size_t limit) {
  if (!valid()) return IoStatus::Closed;
  std::size_t got = 0;
  while (got < limit) {
    const std::ptrdiff_t count = read_chunk(native(handle_), into, limit - got);
    if (count == 0) return IoStatus::Closed;  // hung up
    if (count < 0) return nothing_more(got);
    got += static_cast<std::size_t>(count);
  }
  return read_so_far(got);
}

IoStatus Socket::write(std::vector<std::uint8_t>& bytes) {
  if (!valid()) return IoStatus::Closed;
  std::size_t sent = 0;
  while (sent < bytes.size()) {
    const std::size_t offered = std::min(bytes.size() - sent, kMostBytesSentAtOnce);
    const auto took = send(native(handle_), reinterpret_cast<const char*>(bytes.data() + sent),
                           static_cast<int>(offered), kSendFlags);
    if (took <= 0) break;
    sent += static_cast<std::size_t>(took);
  }
  // (Read before forget_sent, whose allocating may leave the system's error saying something else.)
  const IoStatus status = sent == bytes.size() ? IoStatus::Ok : later_or_closed();
  forget_sent(bytes, sent);
  return status;
}

bool Socket::wait(const std::vector<Watched>& sockets, float seconds, Clock& clock) {
  std::vector<Waiting> waiting;
  for (const Watched& watched : sockets) {
    if (can_be_watched(watched)) waiting.push_back({native(handle_of(watched)), events_of(watched), 0});
  }
  return wait_or_sleep(waiting, seconds, clock);
}

std::intptr_t Socket::handle_of(const Watched& watched) {
  return watches_socket(watched) ? watched.socket->handle_ : watched.datagrams->handle_;
}

bool os::wait_or_sleep(std::vector<Waiting>& waiting, float seconds, Clock& clock) {
  const int milliseconds = wait_milliseconds(seconds);
  if (waiting.empty()) {
    // With nothing to watch only the time can end the wait (and Windows refuses an empty list).
    clock.sleep(milliseconds / kMillisecondsPerSecond);
    return false;
  }
  return wait_native(waiting, milliseconds) > 0;
}

}  // namespace redgem::net
