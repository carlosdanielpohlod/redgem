#include "net/datagram/datagram_packet.hpp"

#include <mbedtls/chachapoly.h>

#include <algorithm>
#include <cstring>

#include "core/bits.hpp"

namespace redgem::net {

namespace {

constexpr std::size_t kChannelBytes = 4;
constexpr std::size_t kSequenceBytes = 8;
constexpr std::size_t kChannelAt = 1;
constexpr std::size_t kSequenceAt = kChannelAt + kChannelBytes;
constexpr std::size_t kNonceBytes = 12;
constexpr std::size_t kNonceSequenceAt = kNonceBytes - kSequenceBytes;
// The least a datagram can be: its header, and its tag when it has one (a plaintext one, a header).
constexpr std::size_t kLeastDatagramBytes = kDatagramHeaderBytes;

using Nonce = std::array<unsigned char, kNonceBytes>;
using Header = std::array<unsigned char, kDatagramHeaderBytes>;

std::uint64_t read_big_endian(const std::uint8_t* bytes, std::size_t size) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < size; ++i) value = (value << kBitsPerByte) | bytes[i];
  return value;
}

void write_big_endian(std::uint64_t value, unsigned char* into, std::size_t size) {
  for (std::size_t i = size; i-- > 0;) {
    into[i] = static_cast<unsigned char>(value & kByteMask);
    value >>= kBitsPerByte;
  }
}

Header header_bytes(const DatagramHeader& header) {
  Header bytes{};
  bytes[0] = kDatagramMagic;
  write_big_endian(header.channel, &bytes[kChannelAt], kChannelBytes);
  write_big_endian(header.sequence, &bytes[kSequenceAt], kSequenceBytes);
  return bytes;
}

Nonce nonce_of(Direction direction, std::uint64_t sequence) {
  Nonce nonce{};
  nonce[0] = static_cast<unsigned char>(direction);
  write_big_endian(sequence, &nonce[kNonceSequenceAt], kSequenceBytes);
  return nonce;
}

// Whether a datagram's size can be one of ours: its header at least, the longest at most.
bool datagram_sized(std::size_t size) { return size >= kLeastDatagramBytes && size <= kMaxDatagramBytes; }

// A plaintext datagram's body, as it lies after its header.
bool open_plaintext(const std::uint8_t* bytes, std::size_t size, DatagramBody& body, std::size_t& body_size) {
  body_size = size - kDatagramHeaderBytes;
  std::copy(bytes + kDatagramHeaderBytes, bytes + size, body.begin());
  return true;
}

}  // namespace

struct DatagramCipher::Context {
  mbedtls_chachapoly_context chachapoly;
  Context() { mbedtls_chachapoly_init(&chachapoly); }
  ~Context() { mbedtls_chachapoly_free(&chachapoly); }
  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;
  Context(Context&&) = delete;
  Context& operator=(Context&&) = delete;
};

std::optional<DatagramHeader> datagram_header(const std::uint8_t* bytes, std::size_t size) {
  if (!datagram_sized(size) || bytes[0] != kDatagramMagic) return std::nullopt;
  DatagramHeader header;
  header.channel = static_cast<std::uint32_t>(read_big_endian(&bytes[kChannelAt], kChannelBytes));
  header.sequence = read_big_endian(&bytes[kSequenceAt], kSequenceBytes);
  if (header.sequence == 0) return std::nullopt;
  return header;
}

DatagramCipher::DatagramCipher(const std::optional<DatagramKey>& key, Direction direction) : direction_(direction) {
  if (!key) return;
  context_ = std::make_unique<Context>();
  refused_ = mbedtls_chachapoly_setkey(&context_->chachapoly, key->data()) != 0;
}

DatagramCipher DatagramCipher::refused(Direction direction) {
  DatagramCipher cipher(std::nullopt, direction);
  cipher.refused_ = true;
  return cipher;
}

DatagramCipher::~DatagramCipher() = default;
DatagramCipher::DatagramCipher(DatagramCipher&& other) noexcept = default;
DatagramCipher& DatagramCipher::operator=(DatagramCipher&& other) noexcept = default;

std::string DatagramCipher::seal(const DatagramHeader& header, const std::uint8_t* body, std::size_t size) {
  if (refused_ || header.sequence <= last_sealed_ || size > kMaxDatagramBodyBytes) return {};
  last_sealed_ = header.sequence;
  const Header head = header_bytes(header);
  std::string datagram(head.begin(), head.end());
  if (!encrypted()) return datagram.append(reinterpret_cast<const char*>(body), size);
  datagram.resize(kDatagramHeaderBytes + size + kDatagramTagBytes);
  auto* out = reinterpret_cast<unsigned char*>(datagram.data());
  const Nonce nonce = nonce_of(direction_, header.sequence);
  const int failed =
      mbedtls_chachapoly_encrypt_and_tag(&context_->chachapoly, size, nonce.data(), head.data(), head.size(), body,
                                         out + kDatagramHeaderBytes, out + kDatagramHeaderBytes + size);
  return failed != 0 ? std::string() : datagram;
}

bool DatagramCipher::open(const DatagramHeader& header, const std::uint8_t* bytes, std::size_t size, DatagramBody& body,
                          std::size_t& body_size) const {
  if (refused_) return false;
  if (!encrypted()) return open_plaintext(bytes, size, body, body_size);
  if (size < kDatagramHeaderBytes + kDatagramTagBytes) return false;
  body_size = size - kDatagramHeaderBytes - kDatagramTagBytes;
  const Nonce nonce = nonce_of(direction_, header.sequence);
  const std::uint8_t* tag = bytes + kDatagramHeaderBytes + body_size;
  return mbedtls_chachapoly_auth_decrypt(&context_->chachapoly, body_size, nonce.data(), bytes, kDatagramHeaderBytes,
                                         tag, bytes + kDatagramHeaderBytes, body.data()) == 0;
}

}  // namespace redgem::net
