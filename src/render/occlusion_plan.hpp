#pragma once

// What the compute tier's occlusion culling (occlusion_culling.hpp) is given for a pass: which of
// the pass's batches the card culls, the sphere it tests each copy of them by, and a draw command
// for each part of their meshes in each of its lists. No window and no graphics card needed, so it
// can be tested.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "render/instance_batches.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

// Fewer copies than this are drawn as they are: testing them costs about what drawing them would.
inline constexpr std::size_t kLeastCulledCopies = 32;
inline constexpr int kCullLists = 3;  // seen the frame before; seen now; seen now and not before

// A batch as the culling shader reads it (std430: four counts, then a vec4).
struct CulledBatch {
  std::uint32_t first = 0;          // its slots, from the pass's first
  std::uint32_t count = 0;
  std::uint32_t command_first = 0;  // its parts' commands in list 0; the other lists a list apart
  std::uint32_t command_count = 0;  // 0: drawn as it is, not culled
  float sphere[4] = {};             // around its mesh, in the mesh's own space: center, radius
};

// One indirect draw (DrawElementsIndirectCommand; DrawArraysIndirectCommand reads its first four,
// which are the same while firstIndex and baseVertex are 0). The card writes instance_count.
struct DrawCommand {
  std::uint32_t count = 0;  // indices (or vertices) a copy draws
  std::uint32_t instance_count = 0;
  std::uint32_t first_index = 0;
  std::uint32_t base_vertex = 0;
  std::uint32_t base_instance = 0;
};

// The copies a pass's culling tested, and how many it found seen.
struct CulledCopies {
  std::size_t tested = 0;
  std::size_t shaded = 0;
};

// What a mesh is to the plan: how many indices (or vertices) each of its parts draws, and its bounds.
struct CulledMesh {
  std::vector<std::uint32_t> part_counts;
  Bounds bounds;
};

struct CullPlan {
  std::vector<CulledBatch> batches;  // every batch of the pass, in its order
  std::vector<DrawCommand> commands;  // list 0's, list 1's, then list 2's, each `commands_per_list`
  std::size_t commands_per_list = 0;
  std::size_t slot_count = 0;  // the pass's
  std::size_t culled_copies = 0;

  bool culls(std::size_t batch) const { return batches[batch].command_count > 0; }
  // The first command of a batch's part in `list`.
  std::size_t command_of(std::size_t batch, std::size_t part, int list) const;
  // Where a batch's copies kept in `list` start, among the kept slots.
  std::size_t kept_first(std::size_t batch, int list) const;
};

// Whether the card culls `batch`: copies scattered by the thousands (their records come before
// `scattered_records`), of a mesh with bounds, enough of them to pay.
bool worth_culling(const InstanceBatch& batch, const std::vector<float>& slots, std::size_t scattered_records,
                   const Bounds& bounds);

// The plan of a pass that gathered `batches`, for meshes `meshes`.
CullPlan plan_culling(const InstanceBatches& batches, std::size_t scattered_records,
                      const std::vector<CulledMesh>& meshes);

}  // namespace redgem::render_math
