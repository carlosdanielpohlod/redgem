#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "net/datagram/datagram_packet.hpp"

// What a datagram's body holds: the newest sequence its sender heard of the other way ("heard", 8
// bytes, big-endian; 0 before any), then messages framed as on a TCP connection (frame_buffer.hpp:
// 4 bytes of length, then MessagePack), as many as fit. A body of "heard" alone is a probe, or a
// keepalive.
namespace redgem::net {

inline constexpr std::size_t kHeardBytes = 8;
// The most the frames of one datagram may be.
inline constexpr std::size_t kMaxDatagramFramesBytes = kMaxDatagramBodyBytes - kHeardBytes;

// Gathers framed messages (wire::packed) into the frames of as few datagrams as they fit, in the
// order they came.
class DatagramPacker {
 public:
  // Takes a framed message; false when it is longer than a datagram's frames can be (it goes
  // another way).
  bool add(const std::vector<std::uint8_t>& framed);
  bool empty() const { return bodies_.empty(); }
  // The frames of each datagram, which the packer holds no more.
  std::vector<std::vector<std::uint8_t>> take();

 private:
  std::vector<std::vector<std::uint8_t>> bodies_;
};

// The messages (MessagePack, without their frames) that frames hold, in order. A frame cut short,
// and anything after it, is left out.
std::vector<std::string> messages_in(const std::uint8_t* frames, std::size_t size);

// "Heard", written at the front of a body, and read from one (which holds kHeardBytes at least).
void write_heard(std::uint64_t heard, std::vector<std::uint8_t>& body);
std::uint64_t read_heard(const std::uint8_t* body);

}  // namespace redgem::net
