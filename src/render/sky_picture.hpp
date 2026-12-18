#pragma once

// A sky picture from a game's images folder, decoded to linear light: a Radiance picture (.hdr,
// light brighter than white) or an ordinary PNG, JPEG or static WebP (sRGB, so never brighter than white:
// `sky_intensity` makes up for that). Its size is checked before it is decoded, as every picture's.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "core/float_image.hpp"

namespace redgem::render_detail {

// What a sky picture's file was at a moment: which file the name meant, how large it was, and
// when it was last written (a built game's packed file has no such time, and cannot change
// while it is packed). A kept picture is still the file's picture while its stamp matches one
// taken anew; a rewrite that keeps both the size and the written time is not told apart.
struct SkyPictureStamp {
  std::filesystem::path file;
  std::uintmax_t size = 0;
  std::optional<std::filesystem::file_time_type> written;
  bool archived = false;

  bool operator==(const SkyPictureStamp& other) const {
    return file == other.file && size == other.size && written == other.written && archived == other.archived;
  }
};

// The stamp of the picture `name` means in `folder` now, as load_sky_picture looks for it;
// nothing when there is no such file. Taken before the picture is loaded, so a file changed
// while it loads is noticed the next time it is asked for, not kept as if it were the new one.
std::optional<SkyPictureStamp> sky_picture_stamp(const std::filesystem::path& folder, const std::string& name);

// The picture `name` means in `folder` (as it is, or with .hdr, .png, .jpg, .jpeg or .webp), at most
// `widest` pixels wide. nullopt, said in a warning, when there is none or it cannot be decoded.
std::optional<FloatImage> load_sky_picture(const std::filesystem::path& folder, const std::string& name,
                                           std::uint32_t widest);

}  // namespace redgem::render_detail
