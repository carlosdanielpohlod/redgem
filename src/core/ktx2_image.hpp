#pragma once

// KTX2 pictures of Basis Universal data (glTF's KHR_texture_basisu: ETC1S or UASTC LDR 4x4),
// transcoded on the CPU by the official Basis Universal transcoder into what the graphics card
// takes (see gpu_texture_formats.hpp). What the file claims is checked first (ktx2_header.hpp).

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "core/gpu_texture_formats.hpp"
#include "core/image_header.hpp"

namespace redgem {

// One mipmap level: its size in pixels and its data, blocks (or RGBA8 pixels) row by row.
struct TranscodedLevel {
  ImageSize size;
  std::vector<std::uint8_t> bytes;
};

// Every level of a picture, the full-size one first, all in one format.
struct TranscodedPicture {
  GpuBlockFormat format = GpuBlockFormat::Rgba8;
  bool has_alpha = false;
  std::vector<TranscodedLevel> levels;
};

// A KTX2 picture the transcoder has opened, or refused: opening sets up the picture's tables,
// so a picture a scene keeps holds on to this (ImageData::ktx2_transcoder) and its upload
// transcodes from the same opening instead of opening it again. The transcoder reads the bytes
// it was opened on, so those must stay where they are, unchanged, while this is kept;
// opened_ktx2 reopens when the bytes it is handed are not the ones held. One thread at a time:
// a scene is read on the loader's thread and uploaded on the main thread, one after the other,
// and the transcoder itself is not safe to share between threads at once.
class OpenKtx2 {
 public:
  OpenKtx2();
  ~OpenKtx2();
  OpenKtx2(const OpenKtx2& other);
  OpenKtx2& operator=(const OpenKtx2& other);
  OpenKtx2(OpenKtx2&& other) noexcept;
  OpenKtx2& operator=(OpenKtx2&& other) noexcept;

  // Whether the transcoder took the picture (false: it refused the data, as opens_ktx2 says).
  bool readable() const { return transcoder_ != nullptr; }

 private:
  struct Impl;
  std::shared_ptr<Impl> transcoder_;  // null when the picture was refused
  const std::uint8_t* data_ = nullptr;
  std::size_t size_ = 0;

  friend OpenKtx2 open_ktx2(const std::uint8_t* data, std::size_t size);
  friend const OpenKtx2& opened_ktx2(std::optional<OpenKtx2>& slot, const std::uint8_t* data, std::size_t size);
  friend std::optional<TranscodedPicture> transcode_ktx2(const OpenKtx2& picture, const GpuTextureSupport& support);
  friend bool decode_ktx2_rgba_into(const OpenKtx2& picture, std::uint8_t* output, std::size_t capacity);
};

// The picture opened, readable or refused: a KTX2 header the engine reads (ktx2_header.hpp) of
// ETC1S or UASTC LDR data whose tables the transcoder can set up. (Its levels are not
// transcoded yet.)
OpenKtx2 open_ktx2(const std::uint8_t* data, std::size_t size);

// The opening kept in `slot` for these bytes: opened now when the slot holds none, or one for
// other bytes (a copied picture, whose bytes live elsewhere), and kept in the slot either way,
// refused too, so the same picture is not opened again as it is read and uploaded.
const OpenKtx2& opened_ktx2(std::optional<OpenKtx2>& slot, const std::uint8_t* data, std::size_t size);

// Whether the transcoder takes the file, as open_ktx2 says, opening it for the answer alone.
bool opens_ktx2(const std::uint8_t* data, std::size_t size);

// Every level of a KTX2 picture in the best format a card that takes `support` has for it;
// nullopt when the file is not a KTX2 picture the engine reads, or its data is corrupt.
std::optional<TranscodedPicture> transcode_ktx2(const std::uint8_t* data, std::size_t size,
                                                const GpuTextureSupport& support);
// The same, from a picture already opened (nullopt when it was refused).
std::optional<TranscodedPicture> transcode_ktx2(const OpenKtx2& picture, const GpuTextureSupport& support);

// The full-size picture alone, as RGBA8 (four bytes a pixel, rows from the top), into the
// caller's buffer of `capacity` bytes (at least the header's width x height x 4); false when the
// file is refused, its data is corrupt or the buffer is too small (one too small is not written).
bool decode_ktx2_rgba_into(const std::uint8_t* data, std::size_t size, std::uint8_t* output, std::size_t capacity);
// The same, from a picture already opened (false when it was refused).
bool decode_ktx2_rgba_into(const OpenKtx2& picture, std::uint8_t* output, std::size_t capacity);
// The same, into a buffer of its own.
std::optional<TranscodedLevel> decode_ktx2_rgba(const std::uint8_t* data, std::size_t size);

}  // namespace redgem
