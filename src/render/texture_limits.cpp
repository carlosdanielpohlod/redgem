#include "render/texture_limits.hpp"

#include <algorithm>
#include <optional>

#include <nlohmann/json.hpp>

namespace redgem {
namespace {

constexpr const char* kWhere = "game.json: textures.";

// Whether a max_size can be used: no cap, or a whole number from the smallest cap to the largest.
bool usable_cap(const nlohmann::json& value) {
  if (!value.is_number_integer()) return false;
  const auto cap = value.get<long long>();
  return cap == kUncappedTextureSize || (cap >= kSmallestTextureCap && cap <= kLargestTextureCap);
}

void read_max_size(const nlohmann::json& textures, TextureLimitsReading& reading) {
  if (!textures.contains(kTextureMaxSizeKey)) return;
  const nlohmann::json& value = textures[kTextureMaxSizeKey];
  if (usable_cap(value)) {
    reading.limits.max_size = value.get<int>();
    return;
  }
  reading.warnings.push_back(std::string(kWhere) + kTextureMaxSizeKey + " must be 0 or a whole number from " +
                             std::to_string(kSmallestTextureCap) + " to " + std::to_string(kLargestTextureCap) +
                             "; textures keep their sizes");
}

// The compression a name asks for; nothing for a name that asks for none of them.
std::optional<TextureCompression> compression_named(const std::string& name) {
  if (name == kAutoCompression) return TextureCompression::Auto;
  if (name == kDriverCompression) return TextureCompression::Driver;
  if (name == kNoCompression) return TextureCompression::None;
  return std::nullopt;
}

void read_compression(const nlohmann::json& textures, TextureLimitsReading& reading) {
  if (!textures.contains(kTextureCompressionKey)) return;
  const nlohmann::json& value = textures[kTextureCompressionKey];
  const std::string name = value.is_string() ? value.get<std::string>() : std::string();
  if (const auto compression = compression_named(name)) {
    reading.limits.compression = *compression;
    return;
  }
  reading.warnings.push_back(std::string(kWhere) + kTextureCompressionKey + " must be \"" + kNoCompression + "\", \"" +
                             kDriverCompression + "\" or \"" + kAutoCompression + "\"; textures are not compressed");
}

}  // namespace

int scene_anisotropy(float largest) {
  if (largest < static_cast<float>(kLeastAnisotropy)) return 0;
  return std::min(static_cast<int>(largest), kSceneAnisotropy);
}

TextureLimitsReading texture_limits_from_json(const nlohmann::json& textures) {
  TextureLimitsReading reading;
  if (!textures.is_object()) {
    reading.warnings.push_back(std::string("game.json: ") + kTexturesKey + " must be an object; it is left out");
    return reading;
  }
  read_max_size(textures, reading);
  read_compression(textures, reading);
  return reading;
}

}  // namespace redgem
