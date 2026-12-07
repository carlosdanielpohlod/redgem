#include "render/compressed_textures.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#if defined(GRAPHICS_API_OPENGL_ES3)
#include <GLES3/gl3.h>
#else
#include "external/glad.h"  // raylib's loader: its functions are loaded once raylib opens a window
#endif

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

Texture2D upload_driver_compressed(const Image& picture) {
  const std::optional<DriverFormat> format = driver_format(picture.format);
  if (!format || !driver_compresses()) return Texture2D{};
  Image chain = ImageCopy(picture);
  if (chain.mipmaps <= 1) ImageMipmaps(&chain);  // (a color picture brings its own: render/srgb_mipmaps.hpp)
  const unsigned int id = driver_compressed_texture(chain, *format);
  const int levels = chain.mipmaps;
  UnloadImage(chain);
  if (id == 0) return Texture2D{};
  return Texture2D{id, picture.width, picture.height, levels, format->compressed};
}

}  // namespace redgem::render_detail
