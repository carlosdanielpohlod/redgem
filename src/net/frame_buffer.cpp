#include "net/frame_buffer.hpp"

#include <algorithm>
#include <cstddef>

#include "core/bits.hpp"

namespace redgem::net {

namespace {

constexpr std::size_t kLengthBytes = 4;

// The length the bytes at `start` announce.
std::size_t announced_length(const std::vector<std::uint8_t>& bytes, std::size_t start) {
  std::size_t length = 0;
  for (std::size_t i = 0; i < kLengthBytes; ++i) length = (length << kBitsPerByte) | bytes[start + i];
  return length;
}

}  // namespace

std::vector<std::uint8_t> frame(const std::vector<std::uint8_t>& message) {
  // (Sized once and written in place: appending after the length bytes made GCC's optimizer see
  // a copy into a buffer of no size, a false -Wstringop-overflow.)
  std::vector<std::uint8_t> out(kLengthBytes + message.size());
  const auto length = static_cast<std::uint32_t>(message.size());
  for (std::size_t i = 0; i < kLengthBytes; ++i) {
    const int shift = static_cast<int>(kLengthBytes - 1 - i) * kBitsPerByte;
    out[i] = static_cast<std::uint8_t>((length >> shift) & kByteMask);
  }
  std::copy(message.begin(), message.end(), out.begin() + static_cast<std::ptrdiff_t>(kLengthBytes));
  return out;
}

void FrameBuffer::compact(std::size_t incoming) {
  if (oversized(incoming)) return shrink(incoming);
  if (taken_ == 0) return;  // (nothing to forget: nothing moves)
  moved_ += buffered();
  bytes_.erase(bytes_.begin(), bytes_.begin() + static_cast<std::ptrdiff_t>(taken_));
  taken_ = 0;
}

bool FrameBuffer::oversized(std::size_t incoming) const {
  return bytes_.capacity() > kRetainedFrameBytes && (buffered() + incoming) * kShrinkRatio < bytes_.capacity();
}

// (A copy is the only shrink the standard promises: shrink_to_fit may keep the memory.) The bytes
// not taken yet are copied once, into room for what arrives too.
void FrameBuffer::shrink(std::size_t incoming) {
  moved_ += buffered();
  std::vector<std::uint8_t> kept;
  kept.reserve(std::max(kRetainedFrameBytes, buffered() + incoming));
  kept.assign(bytes_.begin() + static_cast<std::ptrdiff_t>(taken_), bytes_.end());
  bytes_.swap(kept);
  taken_ = 0;
}

void FrameBuffer::append(const std::uint8_t* bytes, std::size_t count) {
  if (broken_) return;
  compact(count);  // once for everything taken since the last append, however many messages that was
  bytes_.insert(bytes_.end(), bytes, bytes + count);
}

bool FrameBuffer::length_arrived() const { return !broken_ && buffered() >= kLengthBytes; }

bool FrameBuffer::message_waiting() const {
  if (!length_arrived()) return false;
  const std::size_t length = announced_length(bytes_, taken_);
  return length > kMaxFrameBytes || buffered() >= kLengthBytes + length;
}

std::optional<std::string> FrameBuffer::next() {
  if (!length_arrived()) return std::nullopt;
  const std::size_t length = announced_length(bytes_, taken_);
  if (length > kMaxFrameBytes) {
    broken_ = true;
    std::vector<std::uint8_t>().swap(bytes_);  // nothing more is read: all its memory goes back
    taken_ = 0;
    return std::nullopt;
  }
  if (buffered() < kLengthBytes + length) return std::nullopt;
  const auto first = bytes_.begin() + static_cast<std::ptrdiff_t>(taken_ + kLengthBytes);
  taken_ += kLengthBytes + length;
  return std::string(first, first + static_cast<std::ptrdiff_t>(length));
}

}  // namespace redgem::net
