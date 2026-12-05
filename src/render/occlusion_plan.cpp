#include "render/occlusion_plan.hpp"

#include <cmath>

namespace redgem::render_math {
namespace {

constexpr int kCenterX = 0;
constexpr int kCenterY = 1;
constexpr int kCenterZ = 2;
constexpr int kRadius = 3;

// Every record of a batch is a scattered copy's (theirs come first, in runs).
bool all_scattered(const InstanceBatch& batch, const std::vector<float>& slots, std::size_t scattered_records) {
  const auto last = static_cast<std::size_t>(slots[batch.first + batch.count - 1]);
  const auto first = static_cast<std::size_t>(slots[batch.first]);
  return first < scattered_records && last < scattered_records;
}

void set_sphere(CulledBatch& culled, const Bounds& bounds) {
  const Vec3 center = bounds.center();
  const Vec3 half = bounds.half_extents();
  culled.sphere[kCenterX] = center.x;
  culled.sphere[kCenterY] = center.y;
  culled.sphere[kCenterZ] = center.z;
  culled.sphere[kRadius] = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
}

void add_parts(CullPlan& plan, CulledBatch& culled, const CulledMesh& mesh) {
  culled.command_first = static_cast<std::uint32_t>(plan.commands.size());
  culled.command_count = static_cast<std::uint32_t>(mesh.part_counts.size());
  for (const std::uint32_t count : mesh.part_counts) plan.commands.push_back(DrawCommand{count});
}

// Lists 1 and 2 are list 0 again: their counts come from the card.
void repeat_lists(CullPlan& plan) {
  plan.commands_per_list = plan.commands.size();
  const std::vector<DrawCommand> first_list = plan.commands;
  for (int list = 1; list < kCullLists; ++list) plan.commands.insert(plan.commands.end(), first_list.begin(), first_list.end());
}

}  // namespace

std::size_t CullPlan::command_of(std::size_t batch, std::size_t part, int list) const {
  return batches[batch].command_first + part + static_cast<std::size_t>(list) * commands_per_list;
}

std::size_t CullPlan::kept_first(std::size_t batch, int list) const {
  return static_cast<std::size_t>(list) * slot_count + batches[batch].first;
}

bool worth_culling(const InstanceBatch& batch, const std::vector<float>& slots, std::size_t scattered_records,
                   const Bounds& bounds) {
  const bool many = batch.count >= kLeastCulledCopies;
  return many && bounds.valid && all_scattered(batch, slots, scattered_records);
}

CullPlan plan_culling(const InstanceBatches& batches, std::size_t scattered_records,
                      const std::vector<CulledMesh>& meshes) {
  CullPlan plan;
  plan.slot_count = batches.slots().size();
  for (const InstanceBatch& batch : batches.batches()) {
    CulledBatch culled{static_cast<std::uint32_t>(batch.first), static_cast<std::uint32_t>(batch.count)};
    const CulledMesh& mesh = meshes[static_cast<std::size_t>(batch.mesh)];
    if (worth_culling(batch, batches.slots(), scattered_records, mesh.bounds)) {
      set_sphere(culled, mesh.bounds);
      add_parts(plan, culled, mesh);
      plan.culled_copies += batch.count;
    }
    plan.batches.push_back(culled);
  }
  repeat_lists(plan);
  return plan;
}

}  // namespace redgem::render_math
