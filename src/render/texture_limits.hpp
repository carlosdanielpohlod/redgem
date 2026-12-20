#pragma once

// How much of the graphics card's memory a game's scene textures may take, as game.json's
// "textures" section says (experimental):
//   "textures": {"max_size": 2048, "compression": "auto"}
// max_size caps the longest side of every texture of a scene, those inside .glb models included:
// a bigger one is scaled down, in proportion, as it is loaded (0, the default, keeps every size).
// "compression" says how they are compressed for the card, at a quarter to an eighth of the
// memory: "none", the default, keeps them as they are; "driver" asks the graphics driver to
// compress them as they go up (BC1 without alpha, BC3 with it), where it can, which is desktop
// cards taking BC formats; "auto" does that and, where the driver cannot (OpenGL ES, Android and
// the web), compresses them with the engine's own encoder instead (ETC2 there), so a game gets
// compressed textures on every platform that takes them. A picture with no alpha in it takes the
// smaller opaque format either way.

#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace redgem {

inline constexpr const char* kTexturesKey = "textures";
inline constexpr const char* kTextureMaxSizeKey = "max_size";
inline constexpr const char* kTextureCompressionKey = "compression";
inline constexpr const char* kNoCompression = "none";
inline constexpr const char* kDriverCompression = "driver";
inline constexpr const char* kAutoCompression = "auto";
inline constexpr int kUncappedTextureSize = 0;
// The smallest cap a game may set (smaller would blur any texture) and the largest (what the
// biggest picture a game may carry is).
inline constexpr int kSmallestTextureCap = 64;
inline constexpr int kLargestTextureCap = 16384;

// How a game's scene textures are compressed for the graphics card (see above).
enum class TextureCompression { None, Driver, Auto };

struct TextureLimits {
  int max_size = kUncappedTextureSize;
  TextureCompression compression = TextureCompression::None;
  bool operator==(const TextureLimits& other) const {
    return max_size == other.max_size && compression == other.compression;
  }
};

// The "textures" section, with a warning for each field that cannot be used (it keeps its default).
struct TextureLimitsReading {
  TextureLimits limits;
  std::vector<std::string> warnings;
};
TextureLimitsReading texture_limits_from_json(const nlohmann::json& textures);

// How many times over a scene's textures are filtered along a slant (anisotropic filtering), so
// ground and walls seen at a low angle stay sharp: as many as wanted, or as the card takes.
inline constexpr int kSceneAnisotropy = 16;
inline constexpr int kLeastAnisotropy = 2;  // fewer is no filtering along a slant at all
// What a card that filters at most `largest` times along a slant (0: not at all) is asked for: 0
// for none.
int scene_anisotropy(float largest);

}  // namespace redgem
