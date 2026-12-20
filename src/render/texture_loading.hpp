#pragma once

// Pictures onto the graphics card: the images a scene carries and the files of a game's images
// folder. Nothing oversized or of another kind than PNG, JPEG, static WebP and KTX2 (Basis
// Universal) is ever decoded. A scene's KTX2 picture with mipmaps stays compressed on a card that
// takes BCn, ASTC or ETC2 (see compressed_textures.hpp); anything else goes up as RGBA8.

#include <raylib.h>

#include <filesystem>
#include <optional>
#include <string>

#include "render/texture_limits.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_detail {

// A bounded PNG, JPEG, static WebP or KTX2 (its full-size level) decoded on the CPU to RGBA8 or
// what raylib reads it as. Caller releases the image.
Image decode_picture(const std::vector<std::uint8_t>& encoded);

// What the textures of the scenes loaded from now on may take of the card (see texture_limits.hpp):
// their longest side capped, and compressed as they go up. Set before a game's first scene
// loads; any thread may decode pictures after.
void set_scene_texture_limits(const TextureLimits& limits);

// The limits above for as long as it lives, and none again after.
class SceneTextureLimitsInForce {
 public:
  explicit SceneTextureLimitsInForce(const TextureLimits& limits) { set_scene_texture_limits(limits); }
  ~SceneTextureLimitsInForce() { set_scene_texture_limits({}); }
  SceneTextureLimitsInForce(const SceneTextureLimitsInForce&) = delete;
  SceneTextureLimitsInForce& operator=(const SceneTextureLimitsInForce&) = delete;
};

// A scene's image as a texture surfaces are drawn with, smaller copies of itself included: made in
// linear light for a color picture (`use`, see render/srgb_mipmaps.hpp), by the card for the
// others. Its missing or undecodable data becomes an opaque checkerboard, with a warning.
Texture2D load_scene_texture(const ImageData& image, PictureUse use);
// The same from a picture already decoded (see decode_scene_picture); `image` when it is empty.
Texture2D load_scene_texture(const ImageData& image, const DecodedPicture& decoded, PictureUse use);

// A scene's image decoded on the CPU, on any thread (a color one with its smaller copies): marked
// unreadable when it cannot be, and left empty (for load_scene_texture to do) when it is a KTX2
// picture that may stay compressed.
DecodedPicture decode_scene_picture(const ImageData& image, PictureUse use);

// The first file of `folder` that `name` can mean (as it is, or with a picture's extension), as
// a texture. Missing, refused and undecodable files become an opaque checkerboard, with a warning.
// Every result is independently owned by the caller, including placeholders.
// Its import settings' max_size (core/import_settings.hpp) applies: a bigger picture is scaled down.
// When they ask for mipmaps, a picture of 8-bit texels gets them made in linear light; when they
// ask for compression, it goes up compressed however the card can (compressed_textures.hpp).
Texture2D load_picture_file(const std::filesystem::path& folder, const std::string& name);

// The file load_picture_file reads for `name`; nullopt when there is none.
std::optional<std::filesystem::path> picture_file(const std::filesystem::path& folder, const std::string& name);

// Scales a decoded picture down so that no side is longer than `max_size` (kNoSizeLimit: none).
void fit_picture(Image& image, int max_size);

}  // namespace redgem::render_detail
