#include "render/texture_loading.hpp"

#include <rlgl.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

#include "core/image_header.hpp"
#include "core/import_settings.hpp"
#include "core/ktx2_header.hpp"
#include "core/ktx2_image.hpp"
#include "core/log.hpp"
#include "core/safe_path.hpp"
#include "core/webp_image.hpp"
#include "render/compressed_textures.hpp"
#include "render/frame_hitches.hpp"
#include "render/gl_extras.hpp"
#include "render/srgb_mipmaps.hpp"

namespace redgem::render_detail {
namespace {

// How a picture's file may be named: as asked for, or with one of the kinds of picture read.
constexpr const char* kPictureExtensions[] = {"", ".png", ".jpg", ".jpeg", ".webp", ".ktx2"};
constexpr int kMissingPictureSide = 64;  // a small, opaque diagnostic pattern
constexpr int kMissingPictureCell = 8;
constexpr int kMipShrink = 2;  // each smaller copy is half the one before, each way
constexpr ::Color kMissingPink{255, 0, 255, 255};
constexpr ::Color kMissingBlack{0, 0, 0, 255};

Texture2D missing_picture_texture() {
  Image checks = GenImageChecked(kMissingPictureSide, kMissingPictureSide, kMissingPictureCell, kMissingPictureCell,
                                 kMissingPink, kMissingBlack);
  const Texture2D texture = LoadTextureFromImage(checks);
  UnloadImage(checks);
  return texture;
}
Texture2D texture_or_placeholder(const Image& decoded) {
  return IsImageValid(decoded) ? LoadTextureFromImage(decoded) : missing_picture_texture();
}

Image decode_webp_picture(const EncodedImage& encoded) {
  const ImageSize size = encoded.dimensions();
  const int width = static_cast<int>(size.width);
  const int height = static_cast<int>(size.height);
  const auto capacity = static_cast<std::size_t>(width) * height * kRgbaChannels;
  // The decoder writes every pixel; use raylib's uninitialized allocator, paired with MemFree.
  auto* data = static_cast<std::uint8_t*>(RL_MALLOC(capacity));
  if (data == nullptr) return {};
  if (decode_webp_rgba_into(encoded, data, capacity, width * kRgbaChannels))
    return {data, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  MemFree(data);
  return {};
}

// A KTX2 picture's full-size level as RGBA8, transcoded straight into memory raylib owns (MemFree,
// as UnloadImage does): from the opening kept in `slot` when the scene carries one, so the
// picture is not opened again for its upload.
Image decode_ktx2_picture(const std::vector<std::uint8_t>& encoded, std::optional<OpenKtx2>* slot = nullptr) {
  const std::optional<Ktx2Header> header = read_ktx2_header(encoded.data(), encoded.size());
  if (!header) return {};
  const int width = static_cast<int>(header->size.width);
  const int height = static_cast<int>(header->size.height);
  const auto capacity = static_cast<std::size_t>(width) * height * kRgbaChannels;
  auto* data = static_cast<std::uint8_t*>(RL_MALLOC(capacity));
  if (data == nullptr) return {};
  const bool decoded = slot != nullptr
                           ? decode_ktx2_rgba_into(opened_ktx2(*slot, encoded.data(), encoded.size()), data, capacity)
                           : decode_ktx2_rgba_into(encoded.data(), encoded.size(), data, capacity);
  if (decoded) return {data, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  MemFree(data);
  return {};
}

// Whether a picture is a KTX2 one that brought its own mipmaps (what the card may take compressed).
bool brings_mipmaps(const std::vector<std::uint8_t>& encoded) {
  const std::optional<Ktx2Header> header = read_ktx2_header(encoded.data(), encoded.size());
  return header && header->levels > 1;
}

// Filtered so that floors stay sharp at grazing angles, as far along a slant as the card takes
// (asked once: the answer never changes).
Texture2D filtered(Texture2D texture) {
  static const int slant = scene_anisotropy(largest_anisotropy());
  if (texture.id == 0) return texture;
  SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
  if (slant > 0) rlTextureParameters(texture.id, RL_TEXTURE_FILTER_ANISOTROPIC, slant);
  return texture;
}

// With the smaller copies the card makes for it, filtered.
Texture2D with_smaller_copies(Texture2D texture) {
  if (texture.id != 0) GenTextureMipmaps(&texture);
  return filtered(texture);
}

// The channels of a picture of 8-bit texels (gray, gray and alpha, RGB or RGBA); 0 for any other
// format.
int byte_channels(int format) {
  switch (format) {
    case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE:
      return kGrayChannels;
    case PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA:
      return kGrayAlphaChannels;
    case PIXELFORMAT_UNCOMPRESSED_R8G8B8:
      return kRgbChannels;
    case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8:
      return kRgbaChannels;
    default:
      return 0;
  }
}

// The bytes of a picture and the smaller copies it holds.
int chain_size(const Image& picture) {
  int bytes = 0;
  int width = picture.width;
  int height = picture.height;
  for (int level = 0; level < picture.mipmaps; ++level) {
    bytes += GetPixelDataSize(width, height, picture.format);
    width = std::max(1, width / kMipShrink);
    height = std::max(1, height / kMipShrink);
  }
  return bytes;
}

// A color picture of 8-bit texels with its smaller copies made in linear light
// (render/srgb_mipmaps.hpp); empty when there is no memory for them. Caller releases it.
Image with_linear_mipmaps(const Image& picture, int channels, MipColors colors = MipColors::Plain) {
  const std::size_t size = srgb_chain_bytes(picture.width, picture.height, channels);
  auto* bytes = static_cast<std::uint8_t*>(RL_MALLOC(size));
  if (bytes == nullptr) return Image{};
  const int levels = write_srgb_mip_chain(static_cast<const std::uint8_t*>(picture.data), picture.width, picture.height,
                                          channels, bytes, colors);
  return Image{bytes, picture.width, picture.height, levels, picture.format};
}

// On the card as it is, with the smaller copies it brought, or the card's own.
Texture2D plain_texture(const Image& picture) {
  if (picture.mipmaps > 1) return filtered(LoadTextureFromImage(picture));
  return with_smaller_copies(LoadTextureFromImage(picture));
}

// A KTX2 picture that brought its own mipmaps, on a card that takes a compressed format: it stays
// compressed there. (A single level would get no mipmaps: the card makes none for compressed
// textures, so that picture goes up decoded, as any other.)
bool goes_up_compressed(const std::vector<std::uint8_t>& encoded) {
  return brings_mipmaps(encoded) && is_block_compressed(best_block_format(gpu_texture_support(), false));
}

// The texture of a KTX2 picture kept compressed; an empty one (id 0) for any other picture.
// Transcoded from the opening the scene read kept with the picture, not a second one.
Texture2D compressed_scene_texture(const ImageData& image) {
  if (!goes_up_compressed(image.encoded)) return Texture2D{};
  const std::optional<TranscodedPicture> picture = transcode_ktx2(
      opened_ktx2(image.ktx2_transcoder, image.encoded.data(), image.encoded.size()), gpu_texture_support());
  return picture ? upload_compressed(*picture) : Texture2D{};
}

// What a game's textures may take of the card (see texture_limits.hpp): set once, before its scenes
// load, and read by whichever thread decodes their pictures.
std::atomic<int>& texture_cap() {
  static std::atomic<int> cap{kUncappedTextureSize};
  return cap;
}
std::atomic<TextureCompression>& scene_compression() {
  static std::atomic<TextureCompression> compression{TextureCompression::None};
  return compression;
}

// A decoded picture on the card with its smaller copies: compressed as the game asks (by the
// driver, or however the card can), as it is when it cannot be or the game does not ask.
Texture2D card_texture(const Image& picture) {
  const TextureCompression compression = scene_compression().load();
  if (compression != TextureCompression::None) {
    const Texture2D compressed =
        compression == TextureCompression::Auto ? upload_auto_compressed(picture) : upload_driver_compressed(picture);
    if (compressed.id != 0) return filtered(compressed);
  }
  return plain_texture(picture);
}

// Whether a picture gets its smaller copies made in linear light: a color one (a cut-out's too) of
// 8-bit texels (`channels` from byte_channels). Deeper formats keep theirs and get the card's copies.
bool gets_linear_mipmaps(PictureUse use, int channels) { return use != PictureUse::Data && channels != 0; }

// How the smaller copies of a picture read as `use` average its colors: a cut-out's by its alpha.
MipColors mip_colors(PictureUse use) { return use == PictureUse::CutOutColor ? MipColors::ByCover : MipColors::Plain; }

// A scene's picture decoded on the CPU, no bigger than the game's cap, with its smaller copies
// made in linear light when it is a color one (nothing when it cannot be read). Caller releases it.
Image decoded_scene_picture(const ImageData& image, PictureUse use) {
  Image decoded = starts_as_ktx2(image.encoded.data(), image.encoded.size())
                      ? decode_ktx2_picture(image.encoded, &image.ktx2_transcoder)
                      : decode_picture(image.encoded);
  if (!IsImageValid(decoded)) return decoded;
  fit_picture(decoded, texture_cap().load());
  const int channels = byte_channels(decoded.format);
  if (!gets_linear_mipmaps(use, channels)) return decoded;
  const Image chain = with_linear_mipmaps(decoded, channels, mip_colors(use));
  if (!IsImageValid(chain)) return decoded;  // (the card's copies, then)
  UnloadImage(decoded);
  return chain;
}

// The texture of a picture decoded on the CPU.
Texture2D decoded_scene_texture(const ImageData& image, PictureUse use) {
  Image decoded = decoded_scene_picture(image, use);
  if (!IsImageValid(decoded)) {
    log::warning("scene picture is unreadable; using a checkerboard");
    return with_smaller_copies(missing_picture_texture());
  }
  const Texture2D texture = card_texture(decoded);
  UnloadImage(decoded);
  return texture;
}

Image decode_picture_file(const std::filesystem::path& file) {
  const auto encoded = read_file_up_to(file, kMaxEncodedImageBytes);
  if (!encoded) return {};
  Image decoded = decode_picture(*encoded);
  if (IsImageValid(decoded)) fit_picture(decoded, import_settings::texture_settings(file).max_size);
  return decoded;
}

// A picture of a file whose import settings ask for mipmaps, with them made in linear light when
// its texels are bytes (render/srgb_mipmaps.hpp): it is a color picture (UI, particles).
Image with_asked_mipmaps(Image decoded, const std::filesystem::path& file) {
  if (!IsImageValid(decoded)) return decoded;
  const int channels = byte_channels(decoded.format);
  if (channels == 0 || !import_settings::texture_settings(file).mipmaps) return decoded;
  const Image chain = with_linear_mipmaps(decoded, channels);
  if (!IsImageValid(chain)) return decoded;  // (the card's copies, then)
  UnloadImage(decoded);
  return chain;
}

}  // namespace

// Caller owns the contextual warning; failed decoding here is silent.
Image decode_picture(const std::vector<std::uint8_t>& encoded) {
  if (starts_as_ktx2(encoded.data(), encoded.size())) return decode_ktx2_picture(encoded);
  const auto image = EncodedImage::read(encoded.data(), encoded.size());
  if (!image) return {};
  if (image->format() == EncodedImageFormat::Webp) return decode_webp_picture(*image);
  const char* hint = image->format() == EncodedImageFormat::Png ? ".png" : ".jpg";
  return LoadImageFromMemory(hint, encoded.data(), static_cast<int>(encoded.size()));
}

Texture2D load_scene_texture(const ImageData& image, PictureUse use) {
  count_frame_event(FrameEvent::TextureUpload);
  Texture2D texture = compressed_scene_texture(image);
  if (texture.id == 0) texture = decoded_scene_texture(image, use);
  return filtered(texture);
}

Texture2D load_scene_texture(const ImageData& image, const DecodedPicture& decoded, PictureUse use) {
  if (decoded.empty() && !decoded.unreadable) return load_scene_texture(image, use);
  count_frame_event(FrameEvent::TextureUpload);
  if (decoded.unreadable) {
    log::warning("scene picture is unreadable; using a checkerboard");
    return with_smaller_copies(missing_picture_texture());
  }
  // (raylib only reads the pixels of an image it uploads.)
  const Image rows{const_cast<std::uint8_t*>(decoded.pixels.data()), decoded.width, decoded.height, decoded.levels,
                   decoded.format};
  return card_texture(rows);
}

DecodedPicture decode_scene_picture(const ImageData& image, PictureUse use) {
  // (One that may stay compressed on the card is left to the thread that knows the card.)
  if (brings_mipmaps(image.encoded)) return {};
  Image decoded = decoded_scene_picture(image, use);
  if (!IsImageValid(decoded)) return DecodedPicture{0, 0, 0, {}, true};
  const auto* first = static_cast<const std::uint8_t*>(decoded.data);
  const auto bytes = static_cast<std::size_t>(chain_size(decoded));
  DecodedPicture picture{decoded.width, decoded.height, decoded.format, {first, first + bytes}, false, decoded.mipmaps};
  UnloadImage(decoded);
  return picture;
}

std::optional<std::filesystem::path> picture_file(const std::filesystem::path& folder, const std::string& name) {
  return find_asset_file(folder, name, kPictureExtensions);
}

void fit_picture(Image& image, int max_size) {
  const import_settings::PictureSize size{image.width, image.height};
  const import_settings::PictureSize fitted = import_settings::fitted_size(size, max_size);
  if (!(fitted == size)) ImageResize(&image, fitted.width, fitted.height);
}

Texture2D load_picture_file(const std::filesystem::path& folder, const std::string& name) {
  const auto file = picture_file(folder, name);
  Image decoded = file ? with_asked_mipmaps(decode_picture_file(*file), *file) : Image{};
  if (!IsImageValid(decoded)) {
    log::warning("picture '" + printable(name) + "' is missing or unreadable; using a checkerboard");
  }
  Texture2D texture{};
  if (file && IsImageValid(decoded) &&
      import_settings::texture_settings(*file).compression == import_settings::Compression::Auto)
    texture = upload_auto_compressed(decoded, decoded.mipmaps > 1);
  if (texture.id == 0) texture = texture_or_placeholder(decoded);
  UnloadImage(decoded);
  return texture;
}

void set_scene_texture_limits(const TextureLimits& limits) {
  texture_cap().store(limits.max_size);
  scene_compression().store(limits.compression);
}

}  // namespace redgem::render_detail
