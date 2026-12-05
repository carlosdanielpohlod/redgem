#include <doctest/doctest.h>

#include <cmath>

#include "render/occlusion_plan.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr int kGrass = 0;
constexpr int kRock = 1;
constexpr std::uint32_t kBladeIndices = 300;
constexpr std::uint32_t kStemIndices = 60;
constexpr std::uint32_t kRockIndices = 900;
constexpr std::size_t kScattered = 1000;  // records of scattered copies come first

Bounds box(Vec3 min, Vec3 max) { return Bounds{min, max, true}; }

std::vector<CulledMesh> grass_and_rock() {
  return {CulledMesh{{kBladeIndices, kStemIndices}, box({-1.0f, 0.0f, -1.0f}, {1.0f, 2.0f, 1.0f})},
          CulledMesh{{kRockIndices}, box({0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 2.0f})}};
}

}  // namespace

TEST_CASE("many scattered copies of a mesh are culled, each part a command in each list") {
  InstanceBatches batches;
  batches.start();
  batches.add_run(kGrass, 0, kLeastCulledCopies);
  const CullPlan plan = plan_culling(batches, kScattered, grass_and_rock());
  REQUIRE(plan.batches.size() == 1);
  CHECK(plan.culls(0));
  CHECK(plan.culled_copies == kLeastCulledCopies);
  CHECK(plan.commands_per_list == 2);
  REQUIRE(plan.commands.size() == 2 * kCullLists);
  CHECK(plan.commands[plan.command_of(0, 0, 0)].count == kBladeIndices);
  CHECK(plan.commands[plan.command_of(0, 1, 2)].count == kStemIndices);
  for (const DrawCommand& command : plan.commands) CHECK(command.instance_count == 0);  // the card counts
}

TEST_CASE("a culled batch's sphere holds its mesh's bounds") {
  InstanceBatches batches;
  batches.start();
  batches.add_run(kRock, 0, kLeastCulledCopies);
  const CulledBatch culled = plan_culling(batches, kScattered, grass_and_rock()).batches[0];
  CHECK(culled.sphere[0] == doctest::Approx(1.0f));
  CHECK(culled.sphere[1] == doctest::Approx(1.0f));
  CHECK(culled.sphere[2] == doctest::Approx(1.0f));
  CHECK(culled.sphere[3] == doctest::Approx(std::sqrt(3.0f)));
}

TEST_CASE("few copies, objects, and meshes without bounds are drawn as they are") {
  InstanceBatches batches;
  batches.start();
  batches.add_run(kGrass, 0, kLeastCulledCopies - 1);    // too few
  batches.add_run(kRock, kScattered, kLeastCulledCopies);  // an object's records, after the scattered
  std::vector<CulledMesh> meshes = grass_and_rock();
  const CullPlan plan = plan_culling(batches, kScattered, meshes);
  CHECK_FALSE(plan.culls(0));
  CHECK_FALSE(plan.culls(1));
  CHECK(plan.commands.empty());
  meshes[kGrass].bounds.valid = false;
  InstanceBatches unbounded;
  unbounded.start();
  unbounded.add_run(kGrass, 0, kLeastCulledCopies);
  CHECK_FALSE(plan_culling(unbounded, kScattered, meshes).culls(0));
}

TEST_CASE("each list keeps a batch's copies at the batch's place, a pass of slots apart") {
  InstanceBatches batches;
  batches.start();
  batches.add_run(kRock, 0, kLeastCulledCopies);
  batches.add_run(kGrass, kLeastCulledCopies, kLeastCulledCopies);
  const CullPlan plan = plan_culling(batches, kScattered, grass_and_rock());
  const std::size_t pass = 2 * kLeastCulledCopies;
  CHECK(plan.slot_count == pass);
  CHECK(plan.kept_first(1, 0) == kLeastCulledCopies);
  CHECK(plan.kept_first(1, 2) == 2 * pass + kLeastCulledCopies);
  CHECK(plan.command_of(1, 1, 1) == plan.commands_per_list + 2);  // after the rock's one part
}
