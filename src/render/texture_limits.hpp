#pragma once

// How much of the graphics card's memory a game's scene textures may take, as game.json's
// "textures" section says (experimental):
//   "textures": {"max_size": 2048, "compression": "driver"}
// max_size caps the longest side of every texture of a scene, those inside .glb models included:
// a bigger one is scaled down, in proportion, as it is loaded (0, the default, keeps every size).
// "compression": "driver" asks the graphics driver to compress them as they go to the card (BC1
// without alpha, BC3 with it: an eighth to a quarter of the memory), where it can; "none", the
// default, keeps them as they are.

#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace redgem {

inline constexpr const char* kTexturesKey = "textures";
inline constexpr const char* kTextureMaxSizeKey = "max_size";
inline constexpr const char* kTextureCompressionKey = "compression";
inline constexpr const char* kNoCompression = "none";
inline constexpr const char* kDriverCompression = "driver";
inline constexpr int kUncappedTextureSize = 0;
// The smallest cap a game may set (smaller would blur any texture) and the largest (what the
// biggest picture a game may carry is).
inline constexpr int kSmallestTextureCap = 64;
inline constexpr int kLargestTextureCap = 16384;

struct TextureLimits {
  int max_size = kUncappedTextureSize;
  bool driver_compression = false;
  bool operator==(const TextureLimits& other) const {
    return max_size == other.max_size && driver_compression == other.driver_compression;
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
