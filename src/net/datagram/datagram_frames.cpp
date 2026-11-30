#include "net/datagram/datagram_frames.hpp"

#include "core/bits.hpp"

namespace redgem::net {

namespace {

constexpr std::size_t kLengthBytes = 4;  // of a frame (frame_buffer.hpp)

std::uint64_t read_big_endian(const std::uint8_t* bytes, std::size_t size) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < size; ++i) value = (value << kBitsPerByte) | bytes[i];
  return value;
}

// Whether a datagram's frames so far leave room for `framed` too.
bool fits(const std::vector<std::uint8_t>& frames, const std::vector<std::uint8_t>& framed) {
  return frames.size() + framed.size() <= kMaxDatagramFramesBytes;
}

}  // namespace

bool DatagramPacker::add(const std::vector<std::uint8_t>& framed) {
  if (framed.size() > kMaxDatagramFramesBytes) return false;
  if (bodies_.empty() || !fits(bodies_.back(), framed)) bodies_.emplace_back();
  bodies_.back().insert(bodies_.back().end(), framed.begin(), framed.end());
  return true;
}

std::vector<std::vector<std::uint8_t>> DatagramPacker::take() {
  std::vector<std::vector<std::uint8_t>> taken;
  taken.swap(bodies_);
  return taken;
}

std::vector<std::string> messages_in(const std::uint8_t* frames, std::size_t size) {
  std::vector<std::string> messages;
  std::size_t at = 0;
  while (size - at >= kLengthBytes) {
    const std::uint64_t length = read_big_endian(frames + at, kLengthBytes);
    at += kLengthBytes;
    if (length > size - at) break;  // cut short: nothing more of it is used
    const auto* first = reinterpret_cast<const char*>(frames + at);
    messages.emplace_back(first, static_cast<std::size_t>(length));
    at += static_cast<std::size_t>(length);
  }
  return messages;
}

void write_heard(std::uint64_t heard, std::vector<std::uint8_t>& body) {
  for (std::size_t i = kHeardBytes; i-- > 0;)
    body.push_back(static_cast<std::uint8_t>((heard >> (i * kBitsPerByte)) & kByteMask));
}

std::uint64_t read_heard(const std::uint8_t* body) { return read_big_endian(body, kHeardBytes); }

}  // namespace redgem::net
