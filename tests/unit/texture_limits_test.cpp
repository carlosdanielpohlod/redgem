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

TEST_CASE("the textures section caps their size and asks the driver to compress them") {
  const TextureLimitsReading reading = texture_limits_from_json({{"max_size", kCap}, {"compression", "driver"}});
  CHECK(reading.limits.max_size == kCap);
  CHECK(reading.limits.driver_compression);
  CHECK(reading.warnings.empty());
  CHECK_FALSE(texture_limits_from_json({{"compression", "none"}}).limits.driver_compression);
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
  CHECK_FALSE(unknown.limits.driver_compression);
  CHECK(unknown.warnings.size() == 1);
  CHECK(texture_limits_from_json(nlohmann::json::array()).warnings.size() == 1);
}
