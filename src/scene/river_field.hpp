#pragma once

// How the water runs over a river's surface, worked out once when the river is made (pure: no
// window needed). The river's own meters (across it, along it: its mesh's first UV set, see
// flowing_water.hpp) are cut into square texels; rock standing out of the water and the banks past
// its width are solid. The flow is the even flow of the river bent round what is solid: the river's
// stream function, relaxed until the water parts round each rock, runs faster beside it and slows
// before it, and never runs into it or its banks. Foam is made where the water breaks on rock (most
// where it runs straight into it), in rapids and along the banks, then carried down with that flow,
// fading as it goes: trailing in streaks behind each rock and spreading out from the rapids. How
// churned the water is follows the same way, fading much sooner.

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "core/math.hpp"
#include "scene/flowing_water.hpp"

namespace redgem {

// One texel of a river's field: the water's velocity (m/s across and along the river's meters), how
// much foam it carries (0 none to 1 white) and how churned it is (0 calm to 1 boiling).
struct FlowFieldTexel {
  float across = 0.0f;
  float along = 0.0f;
  float foam = 0.0f;
  float churn = 0.0f;
};

// A river's field: `columns` texels across it by `rows` along it, row after row, each `texel` meters
// across and `step` meters along. Column 0's left edge is `across_start` meters across the river
// (its left bank's skirt); row r's middle is r * `step` meters along it.
struct FlowField {
  int columns = 0;
  int rows = 0;
  float texel = 1.0f;
  float step = 1.0f;
  float across_start = 0.0f;
  std::vector<FlowFieldTexel> texels;

  const FlowFieldTexel& at(int column, int row) const;
  // The texel round `across` and `along` meters of the river (the nearest one, inside the field).
  const FlowFieldTexel& near(float across, float along) const;
};

// Whether a point of the river's surface (world space) is in rock or a bank standing out of it.
using SolidAt = std::function<bool(Vec3)>;

// The river's field, its rock found by `solid` (none: an empty function).
FlowField river_field(const RiverShape& river, const SolidAt& solid);

// The most texels a field has across and along a river.
inline constexpr int kMostFieldColumns = 128;
inline constexpr int kMostFieldRows = 4096;

}  // namespace redgem
