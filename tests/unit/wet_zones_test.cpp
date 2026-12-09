#include <doctest/doctest.h>

#include <vector>

#include "render/wet_zones.hpp"
#include "scene/flowing_water.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;
using redgem::test::kTolerance;

namespace {

constexpr float kReach = 1.5f;
constexpr float kHalfSide = 1.0f;

// A zone round a 2 m cube at `middle`.
WetZone zone_at(Vec3 middle, float reach = kReach) {
  WetZone zone;
  zone.box.include(middle - Vec3{kHalfSide, kHalfSide, kHalfSide});
  zone.box.include(middle + Vec3{kHalfSide, kHalfSide, kHalfSide});
  zone.reach = reach;
  return zone;
}

}  // namespace

TEST_CASE("a wet zone wets its box and its reach round it, less and less far out") {
  const WetZone zone = zone_at(Vec3::zero());
  CHECK(wet_distance(zone, Vec3::zero()) == doctest::Approx(-kReach).epsilon(kTolerance));
  CHECK(wet_distance(zone, Vec3{kHalfSide + kReach, 0.0f, 0.0f}) == doctest::Approx(0.0f).epsilon(kTolerance));
  const float corner = wet_distance(zone, Vec3{kHalfSide + 1.0f, kHalfSide + 1.0f, 0.0f});
  CHECK(corner > wet_distance(zone, Vec3{kHalfSide + 1.0f, 0.0f, 0.0f}));  // farther out past a corner
}

TEST_CASE("a zone with no reach or no box wets nothing") {
  CHECK(wets(zone_at(Vec3::zero())));
  CHECK_FALSE(wets(zone_at(Vec3::zero(), 0.0f)));
  CHECK_FALSE(wets(WetZone{Bounds{}, kReach}));
}

TEST_CASE("the wet zones nearest the eye are kept, nearest first, and no more than the shader takes") {
  std::vector<WetZone> zones;
  constexpr float kApart = 20.0f;
  for (std::size_t i = kMaxWetZones + 2; i > 0; --i)
    zones.push_back(zone_at(Vec3{kApart * static_cast<float>(i), 0.0f, 0.0f}));
  zones.push_back(zone_at(Vec3::zero(), 0.0f));  // wets nothing: left out though nearest
  const std::vector<WetZone> nearest = nearest_wet_zones(zones, Vec3::zero());
  REQUIRE(nearest.size() == kMaxWetZones);
  for (std::size_t i = 0; i < nearest.size(); ++i)
    CHECK(nearest[i].box.center().x == doctest::Approx(kApart * static_cast<float>(i + 1)));
}

TEST_CASE("a fall's spray rises from its sheet and pool, not from the calm basin round them") {
  const std::vector<MaterialDesc> materials{sheet_material("Sheet", FallShape{}, FlowLook{}),
                                            flowing_material("Pool", WaterFlow::Pool, FlowLook{}),
                                            flowing_material("Basin", WaterFlow::Basin, FlowLook{})};
  constexpr float kPool = 2.0f;
  constexpr float kBasin = 12.0f;
  FallShape fall;
  fall.points = {{0.0f, 6.0f, 0.0f}, {0.0f, 0.0f, 2.0f}};
  fall.width = 2.0f;
  fall.pool = kPool;
  MeshDesc mesh = fall_mesh("Fall", fall, 0, 1, Vec3::zero());
  const Bounds alone = spray_box(mesh, materials);
  add_basin(mesh, kBasin, 2, fall.points.back());
  const Bounds box = spray_box(mesh, materials);
  REQUIRE(box.valid);
  CHECK(box.max.x - box.min.x == doctest::Approx(alone.max.x - alone.min.x));
  CHECK(box.max.x - box.min.x < kBasin);
  CHECK(box.max.y > fall.points.front().y - kTolerance);
  CHECK_FALSE(spray_box(mesh, {}).valid);  // (its materials unknown: no water)
}
