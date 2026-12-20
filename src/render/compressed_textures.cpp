#include "render/compressed_textures.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if defined(GRAPHICS_API_OPENGL_ES3)
#include <GLES3/gl3.h>
#else
#include "external/glad.h"  // raylib's loader: its functions are loaded once raylib opens a window
#endif

#include "core/block_texture_encoder.hpp"
#include "render/gl_extras.hpp"

namespace redgem::render_detail {
namespace {

#if defined(GRAPHICS_API_OPENGL_ES3)
constexpr bool kOpenGlEs = true;
#else
constexpr bool kOpenGlEs = false;
#endif

// How OpenGL and raylib name each compressed format, in GpuBlockFormat's order. (The extensions'
// names for them, which not every header defines.)
struct GlFormat {
  GLenum internal_format = 0;
  int pixel_format = 0;
};
constexpr GLenum kRgbS3tcDxt1 = 0x83F0;
constexpr GLenum kRgbaS3tcDxt5 = 0x83F3;
constexpr GLenum kRgbaAstc4x4 = 0x93B0;
constexpr GLenum kRgb8Etc2 = 0x9274;
constexpr GLenum kRgba8Etc2Eac = 0x9278;
constexpr GlFormat kGlFormats[] = {{kRgbS3tcDxt1, PIXELFORMAT_COMPRESSED_DXT1_RGB},
                                   {kRgbaS3tcDxt5, PIXELFORMAT_COMPRESSED_DXT5_RGBA},
                                   {kRgbaAstc4x4, PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA},
                                   {kRgb8Etc2, PIXELFORMAT_COMPRESSED_ETC2_RGB},
                                   {kRgba8Etc2Eac, PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA}};
// One for each compressed GpuBlockFormat, in its order (RGBA8, the last, is not uploaded here).
static_assert(std::size(kGlFormats) == static_cast<std::size_t>(GpuBlockFormat::Rgba8),
              "kGlFormats follows GpuBlockFormat");

std::vector<std::string> gl_extensions() {
  GLint count = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &count);
  std::vector<std::string> names;
  for (GLint i = 0; i < count; ++i) {
    const auto* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
    if (name != nullptr) names.emplace_back(name);
  }
  return names;
}

void upload_level(const TranscodedLevel& level, GLint index, GLenum format) {
  glCompressedTexImage2D(GL_TEXTURE_2D, index, format, static_cast<GLsizei>(level.size.width),
                         static_cast<GLsizei>(level.size.height), 0, static_cast<GLsizei>(level.bytes.size()),
                         level.bytes.data());
}

// Sampled from the levels the picture brought (and no others), repeating as glTF's default does.
void use_levels(GLint count) {
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, count - 1);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

// The texture's name on the card, its levels uploaded; 0 when the card refused any of it.
unsigned int uploaded_texture(const TranscodedPicture& picture, GLenum format) {
  forget_errors();
  unsigned int id = 0;
  glGenTextures(1, &id);
  glBindTexture(GL_TEXTURE_2D, id);
  const auto count = static_cast<GLint>(picture.levels.size());
  for (GLint level = 0; level < count; ++level)
    upload_level(picture.levels[static_cast<std::size_t>(level)], level, format);
  use_levels(count);
  glBindTexture(GL_TEXTURE_2D, 0);
  if (no_new_error()) return id;
  glDeleteTextures(1, &id);
  return 0;
}

// Each mip level is half as wide and half as tall as the one before.
constexpr int kMipShrink = 2;
constexpr int kRgbChannels = 3;
constexpr int kRgbaChannels = 4;

// The block format the driver compresses a decoded picture into: BC1 for RGB8, BC3 for RGBA8.
// Anything else stays as it is.
struct DriverFormat {
  GLenum internal_format;
  GLenum pixel_layout;
  PixelFormat compressed;
};
constexpr DriverFormat kRgbToBc1{kRgbS3tcDxt1, GL_RGB, PIXELFORMAT_COMPRESSED_DXT1_RGB};
constexpr DriverFormat kRgbaToBc3{kRgbaS3tcDxt5, GL_RGBA, PIXELFORMAT_COMPRESSED_DXT5_RGBA};

std::optional<DriverFormat> driver_format(int pixel_format) {
  if (pixel_format == PIXELFORMAT_UNCOMPRESSED_R8G8B8) return kRgbToBc1;
  if (pixel_format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) return kRgbaToBc3;
  return std::nullopt;
}

// The levels of a picture's mip chain (raylib's ImageMipmaps: one after the other in one buffer),
// each handed to the driver to compress.
void upload_chain(const Image& chain, const DriverFormat& format) {
  const auto* level = static_cast<const std::uint8_t*>(chain.data);
  int width = chain.width;
  int height = chain.height;
  GLint alignment = 0;
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);  // (RGB8 rows are not a multiple of 4 bytes)
  for (GLint index = 0; index < chain.mipmaps; ++index) {
    glTexImage2D(GL_TEXTURE_2D, index, static_cast<GLint>(format.internal_format), width, height, 0,
                 format.pixel_layout, GL_UNSIGNED_BYTE, level);
    level += static_cast<std::size_t>(GetPixelDataSize(width, height, chain.format));
    width = std::max(1, width / kMipShrink);
    height = std::max(1, height / kMipShrink);
  }
  glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
}

// Whether the driver kept the bound texture compressed: it may take a compressed format and store
// the pixels as they are. (OpenGL ES 3.0 cannot ask; the driver never compresses there.)
bool kept_compressed() {
#if defined(GRAPHICS_API_OPENGL_ES3)
  return false;
#else
  GLint compressed = GL_FALSE;
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &compressed);
  return compressed == GL_TRUE;
#endif
}

// The texture's name on the card, its chain compressed by the driver; 0 when it refused any of it or
// did not compress it.
unsigned int driver_compressed_texture(const Image& chain, const DriverFormat& format) {
  forget_errors();
  unsigned int id = 0;
  glGenTextures(1, &id);
  glBindTexture(GL_TEXTURE_2D, id);
  upload_chain(chain, format);
  use_levels(chain.mipmaps);
  const bool compressed = kept_compressed();
  glBindTexture(GL_TEXTURE_2D, 0);
  if (no_new_error() && compressed) return id;
  glDeleteTextures(1, &id);
  return 0;
}

// Whether this card takes the BC formats the driver compresses into (desktop GL only).
bool driver_compresses() { return !kOpenGlEs && gpu_texture_support().bc; }

bool uploadable(const TranscodedPicture& picture) {
  return is_block_compressed(picture.format) && !picture.levels.empty();
}

// The channels of an RGB8 or RGBA8 picture; 0 for any other format.
int picture_channels(int pixel_format) {
  if (pixel_format == PIXELFORMAT_UNCOMPRESSED_R8G8B8) return kRgbChannels;
  if (pixel_format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) return kRgbaChannels;
  return 0;
}

BlockPictureView picture_view(const Image& picture, const std::uint8_t* pixels, int width, int height) {
  return {pixels, width, height, picture_channels(picture.format)};
}

bool picture_has_alpha(const Image& picture) {
  const auto* pixels = static_cast<const std::uint8_t*>(picture.data);
  return picture_channels(picture.format) == kRgbaChannels &&
         redgem::picture_has_alpha(picture_view(picture, pixels, picture.width, picture.height));
}

// The levels of a picture's mip chain: each level's size and where its pixels start.
struct ChainLevel {
  int width = 0;
  int height = 0;
  std::size_t offset = 0;
};

std::vector<ChainLevel> chain_levels(const Image& chain) {
  std::vector<ChainLevel> levels;
  int width = chain.width;
  int height = chain.height;
  std::size_t offset = 0;
  for (int level = 0; level < chain.mipmaps; ++level) {
    levels.push_back({width, height, offset});
    offset += static_cast<std::size_t>(GetPixelDataSize(width, height, chain.format));
    width = std::max(1, width / kMipShrink);
    height = std::max(1, height / kMipShrink);
  }
  return levels;
}

void copy_without_alpha(const Image& chain, std::uint8_t* pixels) {
  const auto* source = static_cast<const std::uint8_t*>(chain.data);
  std::size_t written = 0;
  for (const ChainLevel& level : chain_levels(chain)) {
    const auto texels = static_cast<std::size_t>(level.width) * level.height;
    for (std::size_t texel = 0; texel < texels; ++texel)
      for (int channel = 0; channel < kRgbChannels; ++channel)
        pixels[written++] = source[level.offset + texel * kRgbaChannels + channel];
  }
}

// The same chain with its alpha left out, level by level; empty when there is no memory for it.
// Caller releases it.
Image without_alpha(const Image& chain) {
  std::size_t bytes = 0;
  for (const ChainLevel& level : chain_levels(chain))
    bytes += static_cast<std::size_t>(level.width) * level.height * kRgbChannels;
  auto* pixels = static_cast<std::uint8_t*>(MemAlloc(static_cast<unsigned int>(bytes)));
  if (pixels == nullptr) return Image{};
  copy_without_alpha(chain, pixels);
  return {pixels, chain.width, chain.height, chain.mipmaps, PIXELFORMAT_UNCOMPRESSED_R8G8B8};
}

// The picture as a chain ready to compress: a copy, its alpha left out when it has none in it (so
// it takes the smaller opaque format), smaller copies made when asked and it brought none.
// Caller releases it; empty when there is no memory for it.
Image chain_to_compress(const Image& picture, bool make_mipmaps) {
  Image chain = ImageCopy(picture);
  if (!IsImageValid(chain)) return chain;
  if (picture_channels(picture.format) == kRgbaChannels && !picture_has_alpha(picture)) {
    const Image opaque = without_alpha(chain);
    if (IsImageValid(opaque)) {
      UnloadImage(chain);
      chain = opaque;
    }
  }
  if (make_mipmaps && chain.mipmaps <= 1) ImageMipmaps(&chain);
  return chain;
}

// The chain encoded by the engine's own encoder in the best format it makes for this card;
// an empty picture when it makes nothing the card takes.
TranscodedPicture encoded_chain(const Image& chain, bool has_alpha) {
  TranscodedPicture encoded;
  encoded.format = encodable_block_format(gpu_texture_support(), has_alpha);
  encoded.has_alpha = has_alpha;
  if (!is_block_compressed(encoded.format)) return encoded;
  const auto* pixels = static_cast<const std::uint8_t*>(chain.data);
  for (const ChainLevel& level : chain_levels(chain)) {
    std::vector<std::uint8_t> bytes =
        encode_block_picture(encoded.format, picture_view(chain, pixels + level.offset, level.width, level.height));
    if (bytes.empty()) return TranscodedPicture{};
    encoded.levels.push_back(
        {ImageSize{static_cast<std::uint32_t>(level.width), static_cast<std::uint32_t>(level.height)},
         std::move(bytes)});
  }
  return encoded;
}

}  // namespace

const GpuTextureSupport& gpu_texture_support() {
  static const GpuTextureSupport support = support_from_extensions(gl_extensions(), kOpenGlEs);
  return support;
}

Texture2D upload_compressed(const TranscodedPicture& picture) {
  if (!uploadable(picture)) return Texture2D{};
  const GlFormat format = kGlFormats[static_cast<std::size_t>(picture.format)];
  const unsigned int id = uploaded_texture(picture, format.internal_format);
  if (id == 0) return Texture2D{};
  const ImageSize size = picture.levels.front().size;
  return Texture2D{id, static_cast<int>(size.width), static_cast<int>(size.height),
                   static_cast<int>(picture.levels.size()), format.pixel_format};
}

Texture2D upload_driver_compressed(const Image& picture, bool make_mipmaps) {
  if (!driver_format(picture.format) || !driver_compresses()) return Texture2D{};
  Image chain = chain_to_compress(picture, make_mipmaps);
  if (!IsImageValid(chain)) return Texture2D{};
  const std::optional<DriverFormat> format = driver_format(chain.format);
  const unsigned int id = format ? driver_compressed_texture(chain, *format) : 0;
  const int levels = chain.mipmaps;
  const int compressed_format = format ? format->compressed : 0;
  UnloadImage(chain);
  if (id == 0) return Texture2D{};
  return Texture2D{id, picture.width, picture.height, levels, compressed_format};
}

Texture2D upload_auto_compressed(const Image& picture, bool make_mipmaps) {
  if (!IsImageValid(picture) || picture_channels(picture.format) == 0) return Texture2D{};
  const Texture2D by_driver = upload_driver_compressed(picture, make_mipmaps);
  if (by_driver.id != 0) return by_driver;
  Image chain = chain_to_compress(picture, make_mipmaps);
  if (!IsImageValid(chain)) return Texture2D{};
  const TranscodedPicture encoded = encoded_chain(chain, picture_has_alpha(picture));
  UnloadImage(chain);
  return upload_compressed(encoded);
}

}  // namespace redgem::render_detail
