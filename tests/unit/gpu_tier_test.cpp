#include <doctest/doctest.h>

#include "render/gpu_tier.hpp"

using namespace redgem::render_detail;

namespace {
constexpr GraphicsVersion kDesktop46{4, 6, false};
constexpr GraphicsVersion kDesktop33{3, 3, false};
constexpr GraphicsVersion kMac41{4, 1, false};
constexpr GraphicsVersion kPhone30{3, 0, true};
constexpr GraphicsVersion kPhone32{3, 2, true};
constexpr GraphicsVersion kDesktop50{5, 0, false};
}  // namespace

TEST_CASE("a desktop card with OpenGL 4.3 or later and its functions is the compute tier") {
  CHECK(tier_of(kComputeVersion, true) == GpuTier::Compute);
  CHECK(tier_of(kDesktop46, true) == GpuTier::Compute);
  CHECK(tier_of(kDesktop50, true) == GpuTier::Compute);
}

TEST_CASE("older OpenGL, a Mac's 4.1 and every OpenGL ES are the basic tier") {
  CHECK(tier_of(kDesktop33, true) == GpuTier::Basic);
  CHECK(tier_of(kMac41, true) == GpuTier::Basic);
  CHECK(tier_of(kPhone30, true) == GpuTier::Basic);
  CHECK(tier_of(kPhone32, true) == GpuTier::Basic);
}

TEST_CASE("a driver that leaves out a compute function is the basic tier, whatever its version") {
  CHECK(tier_of(kDesktop46, false) == GpuTier::Basic);
}

TEST_CASE("the tier variable holds a card down to the basic tier, and never raises one") {
  CHECK(asked_tier(GpuTier::Compute, kBasicTierName) == GpuTier::Basic);
  CHECK(asked_tier(GpuTier::Compute, "") == GpuTier::Compute);
  CHECK(asked_tier(GpuTier::Basic, "compute") == GpuTier::Basic);
}

TEST_CASE("a held tier is the tier, until let go") {
  hold_gpu_tier(GpuTier::Basic);
  CHECK(gpu_tier() == GpuTier::Basic);
  hold_gpu_tier(GpuTier::Compute);
  CHECK(gpu_tier() == GpuTier::Compute);
  hold_gpu_tier(std::nullopt);
}

TEST_CASE("the tiers have names") {
  CHECK(std::string(tier_name(GpuTier::Basic)) == "basic");
  CHECK(std::string(tier_name(GpuTier::Compute)) == "compute");
}
