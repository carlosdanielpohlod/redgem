#include "scene/gltf/gltf_budget.hpp"

#include <algorithm>
#include <limits>
#include <optional>

#include "core/game_files.hpp"
#include "core/image_header.hpp"
#include "core/ktx2_header.hpp"
#include "scene/gltf/gltf_checks.hpp"

namespace redgem::gltf_budget {
namespace {

constexpr std::uint64_t kMost = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t kBytesPerComponent = 4;  // a float or a 32-bit index, as the engine keeps them
constexpr std::uint64_t kBytesPerMegabyte = 1024 * 1024;
constexpr std::uint64_t kBytesPerPixel = 4;  // red, green, blue and alpha, as pictures are decoded
constexpr std::uint64_t kBlockSide = 4;      // the side of a compressed picture's blocks, in pixels
// The most a block takes compressed (BC3, ASTC 4x4 or ETC2 with alpha; BC1 and ETC1 take half).
constexpr std::uint64_t kMostBlockBytes = 16;

// a + b and a * b, staying at the largest number instead of wrapping around.
std::uint64_t plus(std::uint64_t a, std::uint64_t b) { return a > kMost - b ? kMost : a + b; }

std::uint64_t times(std::uint64_t a, std::uint64_t b) { return b != 0 && a > kMost / b ? kMost : a * b; }

std::uint64_t size_of(const std::filesystem::path& file) {
  // (A picture that names no file has an empty path, of no size.)
  return file.empty() ? 0 : game_files::file_size(file).value_or(0);
}

// What the buffers kept apart from the file's own bytes hold: data files, and data written into
// the file's text (which is decoded into a copy of its own).
std::uint64_t buffer_bytes(const cgltf_data& data) {
  std::uint64_t bytes = 0;
  for (cgltf_size i = 0; i < data.buffers_count; ++i) {
    if (data.buffers[i].uri != nullptr) bytes = plus(bytes, data.buffers[i].size);
  }
  return bytes;
}

// Pictures in files of their own are read whole; the ones in the scene's data are copied out of it.
// (A picture that names no file it may read has an empty path, of no size.)
std::uint64_t image_bytes(const cgltf_data& data, const gltf_checks::NamedFiles& files) {
  std::uint64_t bytes = 0;
  for (cgltf_size i = 0; i < data.images_count; ++i) {
    const cgltf_image& image = data.images[i];
    if (image.buffer_view != nullptr) bytes = plus(bytes, image.buffer_view->size);
    bytes = plus(bytes, size_of(files.images[i]));
  }
  return bytes;
}

// (An accessor that claims more elements than one may hold is refused by itself: see gltf_checks.)
std::uint64_t accessor_bytes(const cgltf_data& data) {
  std::uint64_t bytes = 0;
  for (cgltf_size i = 0; i < data.accessors_count; ++i) {
    const cgltf_accessor& accessor = data.accessors[i];
    const std::uint64_t elements = std::min<std::uint64_t>(accessor.count, gltf_checks::kMaxAccessorElements);
    bytes = plus(bytes, times(elements, cgltf_num_components(accessor.type) * kBytesPerComponent));
  }
  return bytes;
}

std::string too_much(std::uint64_t bytes, const char* what) {
  return what + std::to_string(bytes / kBytesPerMegabyte) + " MB of memory, more than the " +
         std::to_string(kMaxSceneBytes / kBytesPerMegabyte) + " MB a scene may";
}

}  // namespace

std::string file_problem(const std::filesystem::path& file) { return file_size_problem(size_of(file)); }

std::string file_size_problem(std::uint64_t bytes) {
  if (bytes <= kMaxSceneBytes) return {};
  return too_much(bytes, "the file alone takes ");
}

std::uint64_t scene_bytes(const cgltf_data& data, const std::filesystem::path& file,
                          const gltf_checks::NamedFiles& files) {
  const std::uint64_t data_bytes = plus(buffer_bytes(data), image_bytes(data, files));
  return plus(plus(size_of(file), data_bytes), accessor_bytes(data));
}

namespace {

std::uint64_t rgba8_size(ImageSize size) { return std::uint64_t{size.width} * size.height * kBytesPerPixel; }

std::uint64_t blocks_across(std::uint32_t side) { return (std::uint64_t{side} + kBlockSide - 1) / kBlockSide; }

// What a KTX2 picture that brought its mipmaps takes where it stays compressed on the card: every
// level it brought, in blocks. Which format it lands in depends on the card and on whether it has
// alpha, neither known here, so it is counted at the largest compressed format's size (an opaque
// picture on BC1 or ETC1 takes half that on the card).
std::uint64_t compressed_size(const Ktx2Header& header) {
  std::uint64_t bytes = 0;
  for (std::uint32_t level = 0; level < header.levels; ++level) {
    const std::uint32_t width = std::max(header.size.width >> level, std::uint32_t{1});
    const std::uint32_t height = std::max(header.size.height >> level, std::uint32_t{1});
    bytes = plus(bytes, times(times(blocks_across(width), blocks_across(height)), kMostBlockBytes));
  }
  return bytes;
}

// What a picture takes once decoded; nothing for one that will not be decoded. A KTX2 picture
// that brought its mipmaps stays compressed on the card and is counted so; one without them goes
// up as RGBA8, like every other kind.
std::uint64_t decoded_size(const ImageData& image) {
  if (const auto ktx2 = read_ktx2_header(image.encoded.data(), image.encoded.size()))
    return ktx2->levels > 1 ? compressed_size(*ktx2) : rgba8_size(ktx2->size);
  const auto picture = EncodedImage::read(image.encoded.data(), image.encoded.size());
  return picture ? rgba8_size(picture->dimensions()) : 0;
}

}  // namespace

std::uint64_t decoded_bytes(const std::vector<ImageData>& images) {
  std::uint64_t bytes = 0;
  for (const ImageData& image : images) {
    // A fallback nothing shows because its texture shows its KTX2 picture is never decoded.
    if (!image.unshown_fallback) bytes = plus(bytes, decoded_size(image));
  }
  return bytes;
}

std::string pictures_problem(const cgltf_data& data, const std::filesystem::path& file,
                             const gltf_checks::NamedFiles& files, const std::vector<ImageData>& images) {
  const std::uint64_t bytes = plus(scene_bytes(data, file, files), decoded_bytes(images));
  if (bytes <= kMaxSceneBytes) return {};
  return too_much(bytes, "with its pictures decoded it would take about ");
}

std::string scene_problem(const cgltf_data& data, const std::filesystem::path& file,
                          const gltf_checks::NamedFiles& files) {
  const std::uint64_t bytes = scene_bytes(data, file, files);
  if (bytes <= kMaxSceneBytes) return {};
  return too_much(bytes, "loading it would take about ");
}

}  // namespace redgem::gltf_budget
