#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

// A datagram of a game's unreliable channel (poses and input commands, see datagram_channel.hpp):
//
//   magic      1 byte    kDatagramMagic
//   channel    4 bytes   the link's channel id, big-endian
//   sequence   8 bytes   big-endian, from 1, one more for each datagram sent one way on a channel
//   body       sealed    ChaCha20-Poly1305, the header above as its associated data
//   tag        16 bytes  (none in a plaintext game: the engine's own tests of the protocol)
//
// The keys come over the link's TLS connection, one for each way, so a datagram is believed only
// as far as TLS is. The nonce is the way it goes and its sequence: under one key it is never the
// same twice, since a cipher seals no sequence that is not past the last it sealed.
namespace redgem::net {

// STUN's first byte always has its two top bits clear: on a port that answers STUN as well (a
// relay's), the two never mix.
inline constexpr std::uint8_t kDatagramMagic = 0xC7;
// The longest datagram sent: within the 1280 bytes every IPv6 path carries, with room for the
// headers of the IP and UDP layers and of a tunnel on the way, so that none is ever cut in pieces.
inline constexpr std::size_t kMaxDatagramBytes = 1200;
inline constexpr std::size_t kDatagramHeaderBytes = 1 + 4 + 8;
inline constexpr std::size_t kDatagramTagBytes = 16;
inline constexpr std::size_t kDatagramKeyBytes = 32;
// The most a body may be (plaintext or not: the same room either way).
inline constexpr std::size_t kMaxDatagramBodyBytes = kMaxDatagramBytes - kDatagramHeaderBytes - kDatagramTagBytes;

// Which way a datagram goes: part of its nonce, so that the two ways never share one, whatever
// their keys.
enum class Direction : std::uint8_t { ToHost = 1, ToGuest = 2 };

struct DatagramHeader {
  std::uint32_t channel = 0;
  std::uint64_t sequence = 0;
};

using DatagramKey = std::array<std::uint8_t, kDatagramKeyBytes>;
// Where a body is opened into: room for the longest, so that opening one allocates nothing.
using DatagramBody = std::array<std::uint8_t, kMaxDatagramBytes>;

// The header of what arrived, read where it lies: nothing when it is not a datagram of ours (another
// first byte, too short or too long, sequence 0). Nothing is allocated for what is not ours.
std::optional<DatagramHeader> datagram_header(const std::uint8_t* bytes, std::size_t size);

// One way's key: what seals the datagrams sent that way, or opens those that arrive. Without a
// key it is plaintext.
class DatagramCipher {
 public:
  DatagramCipher(const std::optional<DatagramKey>& key, Direction direction);
  ~DatagramCipher();
  DatagramCipher(DatagramCipher&& other) noexcept;
  DatagramCipher& operator=(DatagramCipher&& other) noexcept;
  DatagramCipher(const DatagramCipher&) = delete;
  DatagramCipher& operator=(const DatagramCipher&) = delete;

  // A cipher whose key did not take, as a failed key setup leaves one: it seals and opens nothing,
  // so a keyed channel never goes on in plaintext.
  static DatagramCipher refused(Direction direction);

  bool encrypted() const { return context_ != nullptr || refused_; }
  bool refused() const { return refused_; }
  // The datagram of `body` (at most kMaxDatagramBodyBytes) under `header`; empty when its sequence
  // is not past the last this cipher sealed (its nonce would come again), or the body is too long.
  std::string seal(const DatagramHeader& header, const std::uint8_t* body, std::size_t size);
  // Opens a datagram whose header was read (datagram_header): its body into `body` and its length
  // into `body_size`; false when it does not check (it was changed, or sealed with another key or
  // for the other way). Nothing is allocated.
  bool open(const DatagramHeader& header, const std::uint8_t* bytes, std::size_t size, DatagramBody& body,
            std::size_t& body_size) const;

 private:
  struct Context;

  std::unique_ptr<Context> context_;  // null: plaintext
  Direction direction_;
  std::uint64_t last_sealed_ = 0;
  bool refused_ = false;  // its key did not take: nothing is sealed or opened
};

}  // namespace redgem::net
