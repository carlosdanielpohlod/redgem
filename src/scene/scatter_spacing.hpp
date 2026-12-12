#pragma once

// How scattered copies share the ground (Scatter.place's spacing:, apart_from: and clumps:): room
// kept around each copy, as trees keep apart by their crowns, and patches copies gather in, as a
// species grows. Both are the same for the same seed on every machine.

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "core/math.hpp"

namespace redgem {

// Patches copies gather in: about `size` meters across, covering about `share` of the ground
// (above 0, up to 1), thinning out at their edges. No patches while `size` is 0.
struct ScatterClumps {
  float size = 0.0f;
  float share = 1.0f;
};

inline bool clumped(const ScatterClumps& clumps) { return clumps.size > 0.0f; }

// Where the patches of one placing lie: the noise of `seed` (in squares `size` meters a side), and
// the value below which it is a patch, so that they cover their share. All of it at a share of 1.
struct ClumpField {
  float size = 0.0f;
  float threshold = 0.0f;
  std::uint32_t seed = 0;
};
ClumpField clump_field(const ScatterClumps& clumps, std::uint32_t seed);

// The chance a try at (x, z) is kept among those patches (0 to 1): 1 in a patch's heart, 0 between
// patches.
float clump_chance(const ClumpField& field, float x, float z);

// Where copies already stand on the ground's plane, by cells `spacing` meters a side, so that
// whether a new one has room is asked of the copies in the cells around it alone. With no spacing
// (0) there is always room and nothing is kept.
class ScatterClearance {
 public:
  ScatterClearance(float spacing, const std::vector<Vec3>& standing);
  // Whether a copy at (x, z) stands at least `spacing` meters from every one taken.
  bool room_at(float x, float z) const;
  void take(Vec3 point);

 private:
  struct Spot {
    float x = 0.0f;
    float z = 0.0f;
  };
  bool keeps_room() const { return spacing_ > 0.0f; }
  std::int64_t cell_of(float along) const;
  bool clear_in(std::int64_t column, std::int64_t row, Spot spot) const;

  float spacing_ = 0.0f;
  std::unordered_map<std::uint64_t, std::vector<Spot>> cells_;
};

}  // namespace redgem
