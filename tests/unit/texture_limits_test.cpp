#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include "render/texture_limits.hpp"

using namespace redgem;

namespace {
constexpr int kCap = 2048;
}  // namespace

TEST_CASE("a game's textures keep their sizes and are not compressed unless it says so") {
  const TextureLimitsReading reading = texture_limits_from_json(nlohmann::json::object());
  CHECK(reading.limits == TextureLimits{});
  CHECK(reading.warnings.empty());
}

TEST_CASE("the textures section caps their size and says how they are compressed") {
  const TextureLimitsReading reading = texture_limits_from_json({{"max_size", kCap}, {"compression", "driver"}});
  CHECK(reading.limits.max_size == kCap);
  CHECK(reading.limits.compression == TextureCompression::Driver);
  CHECK(reading.warnings.empty());
  CHECK(texture_limits_from_json({{"compression", "auto"}}).limits.compression == TextureCompression::Auto);
  CHECK(texture_limits_from_json({{"compression", "none"}}).limits.compression == TextureCompression::None);
  CHECK(texture_limits_from_json({{"max_size", 0}}).limits.max_size == kUncappedTextureSize);
}

TEST_CASE("what cannot be used of the textures section keeps its default, with a warning") {
  constexpr int kTooSmall = 16;
  constexpr int kTooLarge = 32768;
  for (const nlohmann::json& wrong :
       {nlohmann::json(kTooSmall), nlohmann::json(kTooLarge), nlohmann::json("big"), nlohmann::json(1024.5)}) {
    const TextureLimitsReading reading = texture_limits_from_json({{"max_size", wrong}});
    CHECK(reading.limits.max_size == kUncappedTextureSize);
    CHECK(reading.warnings.size() == 1);
  }
  const TextureLimitsReading unknown = texture_limits_from_json({{"compression", "bc7"}});
  CHECK(unknown.limits.compression == TextureCompression::None);
  CHECK(unknown.warnings.size() == 1);
  CHECK(texture_limits_from_json(nlohmann::json::array()).warnings.size() == 1);
}

TEST_CASE("scene textures are filtered along a slant as far as the card takes, up to sixteen times") {
  constexpr float kNone = 0.0f;
  constexpr float kOne = 1.0f;
  constexpr float kEight = 8.0f;
  constexpr float kSixteen = 16.0f;
  constexpr float kThirtyTwo = 32.0f;
  CHECK(scene_anisotropy(kNone) == 0);  // a card without it is not asked
  CHECK(scene_anisotropy(kOne) == 0);
  CHECK(scene_anisotropy(kEight) == static_cast<int>(kEight));  // never past what the card takes
  CHECK(scene_anisotropy(kSixteen) == kSceneAnisotropy);
  CHECK(scene_anisotropy(kThirtyTwo) == kSceneAnisotropy);
}
