#pragma once

// The meshes and materials of flowing water: rivers that run along a path, downhill where it goes
// down, and waterfalls (a falling sheet and the foam pool where it lands). Pure: no window needed.
//
// Each vertex carries its flow in its UV sets, which the water shader reads (lit_water.hpp):
//   TEXCOORD_0  meters across the flow (0 in the middle, to the right positive) and along it
//               (a pool's: meters east and south of its middle; it flows out from there)
//   TEXCOORD_1  the speed (m/s) and how white the water is there, 0 to 1 (a falling sheet's: how
//               solid it is: less at its frayed edges and as it breaks up falling)

#include <string>
#include <vector>

#include "scene/flow_path.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

inline constexpr float kMostFlowSpeed = 20.0f;   // m/s
inline constexpr float kMostFlowWidth = 200.0f;  // meters
inline constexpr float kMostPoolRadius = 50.0f;  // meters
inline constexpr float kRiverSkirtOut = 0.3f;    // meters a river's edges reach on past its banks

// A river: the middle of its surface (upstream first) and its width there, how fast it runs
// where it is level and of its usual width, and how white it is everywhere (0 to 1) besides what
// steep, fast or narrow water and its banks add.
struct RiverShape {
  std::vector<FlowPoint> path;
  float speed = 1.0f;
  float foam = 0.0f;
};

// The flow of a river at one step along it.
struct FlowState {
  float speed = 0.0f;  // m/s
  float white = 0.0f;  // 0 to 1
};

// How fast and how white the river runs at `sample`, for a river `mean_width` wide on average:
// faster down slopes and through narrows (as much water through less room), whiter where steep
// or fast.
FlowState river_flow(const RiverShape& river, const FlowSample& sample, float mean_width);

// The river's surface, its vertices from `origin` (where its object stands), with `material`.
MeshDesc river_mesh(const std::string& name, const RiverShape& river, int material, Vec3 origin);

inline constexpr float kSheetDensity = 0.8f;   // how solid a sheet still is at its foot (1 at its lip)
inline constexpr float kSheetAeration = 1.0f;  // how soon it takes in air and whitens (as usual)
inline constexpr float kMostAeration = 4.0f;
inline constexpr float kSheetWet = 1.5f;  // meters round a fall that its spray wets
inline constexpr float kMostWet = 10.0f;
inline constexpr float kLeastRopeSpacing = 0.1f;  // meters
inline constexpr float kMostRopeSpacing = 2.0f;
inline constexpr float kLeastRopeLength = 0.5f;
inline constexpr float kMostRopeLength = 30.0f;
inline constexpr float kMostRopeIrregularity = 1.0f;

// A step of a waterfall's profile: where the middle of its sheet passes, `down` meters under its lip
// and `out` meters out from it (the way the water leaves the lip), and how wide it is there (0: as
// wide as it spreads by itself).
struct FallStep {
  float down = 0.0f;
  float out = 0.0f;
  float width = 0.0f;
};

// A waterfall: the curve its sheet falls along (from the lip down; with only the lip and the
// foot, the arc of water thrown off the lip), how wide it is at the lip, how fast it leaves the
// lip, the radius of the foam pool where it lands (0: none), how solid it stays, how soon it
// whitens and how far round it its spray wets the rock. The sheet starts on the water just before
// the lip and bends over it in a round curve, its crest bowed and its sides rounded back like
// thick water's; the pool is a soft round blob. With a profile (its lip and foot as its points),
// the sheet runs from the lip through each step to the foot in straight runs, its bends rounded
// only a little, so it hugs a stepped rock face, as wide at each step as the step says.
struct FallShape {
  std::vector<Vec3> points;
  std::vector<FallStep> profile;
  // How far out from the pool's middle something solid stands (rock, a bank), in meters, along each
  // of its kPoolDirections + 1 ways out (pool_direction); empty: nothing. The foam fades out softly
  // before it, so what cuts the pool leaves no hard line (and the shader does no work for it).
  std::vector<float> pool_stops;
  float width = 1.0f;
  float speed = 1.0f;
  float pool = 0.0f;
  float density = kSheetDensity;    // 0 (all broken into clumps and drops at its foot) to 1 (whole)
  float aeration = kSheetAeration;  // 0 (clear all the way down) to kMostAeration (white soon)
  float wet = kSheetWet;            // meters, 0 (dry round it) to kMostWet
  SheetRopes ropes;                 // its ropes' spacing and length (meters) and how irregular they are
};

// The ways out from a pool's middle its rim is laid along (the last the first again).
inline constexpr int kPoolDirections = 48;
inline constexpr float kNoPoolStop = 1.0e9f;  // meters: nothing stands in the pool that way
// The `index`-th way out from a pool's middle (level, a unit long).
Vec3 pool_direction(int index);
// Where a fall's pool lies: a little over its foot.
Vec3 pool_middle(const FallShape& fall);

// The curve the sheet falls along: from the water before the lip, through the given points (or for
// two, the arc between them).
std::vector<FlowPoint> fall_curve(const FallShape& fall);
// Whether a waterfall's points lead away from its lip (not all straight under it): which way the
// water comes over the lip, so the sheet can bend over it.
bool falls_away(const std::vector<Vec3>& points);
// How fast water that left the lip at `speed` falls after dropping `drop` meters.
float fall_speed(float speed, float drop);

// The waterfall's mesh, from `origin`: its sheet with `sheet`, and its pool (when it has one)
// with `pool`, just over the water it lands on.
MeshDesc fall_mesh(const std::string& name, const FallShape& fall, int sheet, int pool, Vec3 origin);

// A clear mountain river's look, unless a script gives its own (ruby/engine/river.rb's defaults).
inline constexpr Color kFlowColor{0.02f, 0.05f, 0.045f, 1.0f};  // linear: a deep green-blue
inline constexpr Vec3 kFlowAbsorption{0.45f, 0.11f, 0.09f};     // per meter: red goes first
inline constexpr float kFlowRipple = 0.03f;                     // meters
inline constexpr float kFlowRippleLength = 0.6f;

// Meters a basin lies under the foot of its fall: a river it lands in, level with the foot, is drawn
// over it where the two meet, not fighting it for the same pixels.
inline constexpr float kBasinSink = 0.03f;

// Adds to a waterfall's `mesh` the basin it lands in, `radius` meters (0: none) round `middle` (from
// the mesh's origin), with `material` (WaterFlow::Basin): water flowing slowly out from its middle,
// kBasinSink under it, round with the pool's soft lobes, its edge sloping down under the bank past
// its rim. It is the mesh's first part, drawn before (under) the sheet and the pool.
void add_basin(MeshDesc& mesh, float radius, int material, Vec3 middle);

// How flowing water looks: its deep color (linear), absorption per meter, and the height and
// length of its ripples (meters).
struct FlowLook {
  Color color = kFlowColor;
  Vec3 absorption = kFlowAbsorption;
  float ripple = kFlowRipple;
  float ripple_length = kFlowRippleLength;
};

// A water material that flows as `flow` says (not WaterFlow::Still).
MaterialDesc flowing_material(const std::string& name, WaterFlow flow, const FlowLook& look);

// A falling sheet's material: as flowing_material's, taking in air as `fall` says.
MaterialDesc sheet_material(const std::string& name, const FallShape& fall, const FlowLook& look);

// Whether water of this flow is a layer over what is behind it (a falling sheet, a foam pool),
// drawn last and mixed with it, rather than a surface with its own depth.
bool water_layer(WaterFlow flow);

}  // namespace redgem
