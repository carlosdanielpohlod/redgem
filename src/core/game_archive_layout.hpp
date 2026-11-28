#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Where each field of a game archive's header and table records is, shared by its reader
// (game_archive.cpp) and its writer (game_archive_writer.cpp). See game_archive.hpp for the format.
namespace redgem::archive_layout {

inline constexpr std::size_t kU16Bytes = 2;
inline constexpr std::size_t kU32Bytes = 4;
inline constexpr std::size_t kU64Bytes = 8;
inline constexpr unsigned kByteBits = 8;
inline constexpr std::uint8_t kReserved = 0;  // what a record's reserved byte holds
inline constexpr std::uint64_t kNoMask = 0;   // the key of an archive whose bytes are not masked

// The header's fields, after its magic.
inline constexpr std::size_t kVersionAt = 8;
inline constexpr std::size_t kCountAt = 12;
inline constexpr std::size_t kTableOffsetAt = 16;
inline constexpr std::size_t kTableSizeAt = 24;
inline constexpr std::size_t kKeyAt = 32;

// A table record's fields, before its name.
inline constexpr std::size_t kNameLengthAt = 0;
inline constexpr std::size_t kMethodAt = 2;
inline constexpr std::size_t kReservedAt = 3;
inline constexpr std::size_t kCrcAt = 4;
inline constexpr std::size_t kOffsetAt = 8;
inline constexpr std::size_t kSizeAt = 16;
inline constexpr std::size_t kStoredSizeAt = 24;

// A number of `count` bytes, little-endian, at `bytes`.
inline std::uint64_t little_endian(const std::uint8_t* bytes, std::size_t count) {
  std::uint64_t value = 0;
  for (std::size_t i = count; i > 0; --i) value = (value << kByteBits) | bytes[i - 1];
  return value;
}

// Appends a number as `count` bytes, little-endian.
inline void put_little_endian(std::vector<std::uint8_t>& out, std::uint64_t value, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) out.push_back(static_cast<std::uint8_t>(value >> (kByteBits * i)));
}

// splitmix64: one 64-bit word of the mask stream from a seed.
inline std::uint64_t mixed(std::uint64_t seed) {
  constexpr std::uint64_t kGolden = 0x9E3779B97F4A7C15ull;
  constexpr std::uint64_t kMixA = 0xBF58476D1CE4E5B9ull;
  constexpr std::uint64_t kMixB = 0x94D049BB133111EBull;
  constexpr unsigned kShiftA = 30;
  constexpr unsigned kShiftB = 27;
  constexpr unsigned kShiftC = 31;
  std::uint64_t z = seed + kGolden;
  z = (z ^ (z >> kShiftA)) * kMixA;
  z = (z ^ (z >> kShiftB)) * kMixB;
  return z ^ (z >> kShiftC);
}

// XORs `count` bytes that sit at `offset` in the archive with the stream of `key` (applying it
// twice gives the bytes back). Each byte's mask depends only on the key and its place, so any part
// of the archive can be read alone. kNoMask (a plain archive) leaves the bytes as they are.
inline void mask(std::uint8_t* bytes, std::size_t count, std::uint64_t offset, std::uint64_t key) {
  if (key == kNoMask) return;
  std::uint64_t word_at = offset / kU64Bytes;
  std::uint64_t word = mixed(key ^ word_at);
  for (std::size_t i = 0; i < count; ++i) {
    const std::uint64_t at = offset + i;
    if (at / kU64Bytes != word_at) word = mixed(key ^ (word_at = at / kU64Bytes));  // (a new word every 8 bytes)
    bytes[i] ^= static_cast<std::uint8_t>(word >> (kByteBits * (at % kU64Bytes)));
  }
}

// Whether `count` bytes from `offset` lie inside `total` bytes (without the sum wrapping around).
inline bool fits(std::uint64_t offset, std::uint64_t count, std::uint64_t total) {
  return offset <= total && count <= total - offset;
}

}  // namespace redgem::archive_layout
