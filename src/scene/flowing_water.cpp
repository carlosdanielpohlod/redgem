#include "scene/flowing_water.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "scene/scene_config.hpp"

namespace redgem {
namespace {

// --- Rivers -------------------------------------------------------------------------------------
constexpr int kAcrossSegments = 8;           // quads across a river
constexpr int kSkirtColumns = 2;             // and one past each bank
constexpr float kRiverStepShare = 0.25f;     // meters between rows, for each meter of mean width
constexpr float kShortestRiverStep = 0.25f;  // meters
constexpr float kLongestRiverStep = 1.5f;
constexpr float kSlopeSpeedGain = 6.0f;  // a 10 % slope runs 1.6 times as fast as level water
constexpr float kNarrowest = 0.5f;       // the least and most a narrow or wide reach changes speed
constexpr float kWidest = 2.5f;
constexpr float kWhiteSlopeStart = 0.06f;  // drop per meter: from here water starts to break white
constexpr float kWhiteSlopeFull = 0.4f;    // and here it is all white (a cascade)
constexpr float kWhiteSpeedStart = 2.5f;   // m/s
constexpr float kWhiteSpeedFull = 7.0f;
constexpr float kBankWhite = 0.15f;  // the foam along both banks
constexpr float kSkirtOut = 0.3f;    // meters a river's edges reach on past its banks,
constexpr float kSkirtDrop = 0.25f;  // sloping this far down into them: no hard rim floats

// --- Falls --------------------------------------------------------------------------------------
constexpr int kFallAcrossSegments = 16;    // (fine enough that its edges thin out over several columns)
constexpr int kArcSteps = 12;              // points of the arc thrown off a lip, before even steps
constexpr float kFallStep = 0.1f;          // meters between rows: the bend over the lip stays round
constexpr float kApproachShare = 0.3f;     // a sheet starts on the water before its lip, this much of
constexpr float kShortestApproach = 0.5f;  // its width back (meters), so it bends over the lip
constexpr float kLongestApproach = 2.0f;
constexpr float kApproachLift = 0.03f;  // meters over the water it starts on
constexpr float kCrestBow = 0.08f;      // of its width the sheet's middle runs ahead of its edges
constexpr float kEdgeDroop = 0.05f;     // and is over them,
constexpr float kMostEdgeDroop = 0.3f;  // by at most this many meters
constexpr float kFallSpread = 0.35f;    // how much wider a sheet is at its foot than at its lip
constexpr float kGravity = 9.81f;       // m/s²
constexpr float kFootFeather = 0.8f;    // meters over its foot a sheet fades out into the pool
// Of its half width that thins out to nothing at its edges: wide, so the sheet frays into strands
// there rather than ending in a cut, and wandering in and out down the fall (each side out of step
// with the other) by this share of it, along smooth noise of this many cells a meter. (Regular waves
// made both sides one even zigzag, a cut-out edge.)
constexpr float kEdgeShare = 0.35f;
constexpr float kEdgeWander = 0.3f;
constexpr float kEdgeCells = 0.8f;
constexpr float kOtherSideCells = 17.0f;  // where along the noise the right side's wander is read
constexpr std::uint32_t kEdgeHashMultiplier = 0x9E3779B1u;
constexpr std::uint32_t kEdgeHashShift = 15u;
constexpr std::uint32_t kEdgeHashMask = 0xFFFFu;
constexpr float kEdgeHashScale = 1.0f / static_cast<float>(kEdgeHashMask);
// The sides fray more as the sheet falls (this much more of its half width at its foot, at most this
// much in all), and reach in and out with the same noise by this share of its width, so no side is a
// straight line from the lip down.
constexpr float kEdgeFray = 0.3f;
constexpr float kMostEdgeShare = 0.9f;
constexpr float kSideWander = 0.15f;
// A sheet given a profile lies along the rock: its crest's bow fades out over this many meters past
// its lip. Its sides start to wander over as many, so its crest is as wide as the water before it.
constexpr float kBowFade = 1.0f;
// A sheet's sides are the round sides of thick water, not a cut: over this much of its half width
// its face turns round toward each side, by this much at the very edge, and sits back behind
// itself by this much of its width (at most this many meters) there.
constexpr float kSideShare = 0.2f;
constexpr float kSideTurn = 0.9f;  // radians
constexpr float kSideDepth = 0.05f;
constexpr float kMostSideDepth = 0.15f;
constexpr std::size_t kTwoPoints = 2;

// --- Pools --------------------------------------------------------------------------------------
constexpr int kPoolRings = 12;  // (fine enough that it fades out over several before rock near its middle)
constexpr int kPoolSegments = kPoolDirections;
constexpr float kFirstLobes = 3.0f;       // a pool's rim bulges in a few soft lobes, not a circle
constexpr float kFirstLobeDepth = 0.12f;  // (of its radius)
constexpr float kSecondLobes = 5.0f;
constexpr float kSecondLobeDepth = 0.06f;
constexpr float kSecondLobeTurn = 1.3f;  // radians: the two sets of lobes out of step
constexpr float kPoolLift = 0.04f;       // meters over the water it lies on
constexpr float kPoolSpeed = 1.2f;       // m/s out from its middle, slowing to its rim
constexpr float kPoolCore = 0.2f;        // of its radius all white
// Meters a pool fades out over before what stands in it, wider and narrower round it (by this share,
// in this many waves a turn) so the fade's edge is ragged.
constexpr float kPoolMeets = 0.8f;
constexpr float kPoolMeetsWobble = 0.5f;
constexpr float kPoolMeetsWaves = 7.0f;
constexpr float kFullTurn = kTwo * kPi;

// --- Basins -------------------------------------------------------------------------------------
constexpr int kBasinRings = 8;               // rings out to its rim, and one more: its skirt
constexpr int kBasinRows = kBasinRings + 2;  // its middle, its rings and its skirt
constexpr float kBasinSpeed = 0.35f;         // m/s out from its middle, slowing to its rim
constexpr float kBasinSkirt = 0.08f;         // of its radius its edge reaches on past its rim, sloping
                                             // kSkirtDrop down under the bank

// --- Materials ----------------------------------------------------------------------------------
constexpr float kFlowRoughness = 0.04f;
constexpr float kFlowFoamWidth = 0.35f;  // meters of foam where water meets rocks and banks

constexpr Vec3 kUp{0.0f, 1.0f, 0.0f};
constexpr float kSmoothstepThree = 3.0f;  // (the smoothstep polynomial's own number)

float smooth_between(float from, float to, float x) {
  const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
  return t * t * (kSmoothstepThree - kTwo * t);
}

// What a vertex holds: where it is and faces, and its flow (see flowing_water.hpp).
struct FlowVertex {
  Vec3 position;
  Vec3 normal;
  float across = 0.0f;
  float along = 0.0f;
  float speed = 0.0f;
  float white = 0.0f;
};

void add_vertex(PrimitiveDesc& part, const FlowVertex& vertex) {
  part.positions.insert(part.positions.end(), {vertex.position.x, vertex.position.y, vertex.position.z});
  part.normals.insert(part.normals.end(), {vertex.normal.x, vertex.normal.y, vertex.normal.z});
  part.texcoords.insert(part.texcoords.end(), {vertex.across, vertex.along});
  part.texcoords1.insert(part.texcoords1.end(), {vertex.speed, vertex.white});
}

// Two triangles over the quad from (row, column) to the next row and column, facing up a flow's
// surface (its rows `columns` + 1 vertices long).
void add_quad(PrimitiveDesc& part, int row, int column, int columns) {
  const auto stride = static_cast<std::uint32_t>(columns + 1);
  const std::uint32_t a = static_cast<std::uint32_t>(row) * stride + static_cast<std::uint32_t>(column);
  const std::uint32_t b = a + 1;
  const std::uint32_t c = a + stride;
  const std::uint32_t d = c + 1;
  part.indices.insert(part.indices.end(), {a, b, c, b, d, c});
}

void add_quads(PrimitiveDesc& part, std::size_t rows, int columns) {
  for (std::size_t row = 0; row + 1 < rows; ++row) {
    for (int column = 0; column < columns; ++column) add_quad(part, static_cast<int>(row), column, columns);
  }
}

float mean_width(const std::vector<FlowSample>& samples) {
  float total = 0.0f;
  for (const FlowSample& sample : samples) total += sample.width;
  return samples.empty() ? 1.0f : total / static_cast<float>(samples.size());
}

float path_width(const std::vector<FlowPoint>& path) {
  float total = 0.0f;
  for (const FlowPoint& point : path) total += point.width;
  return path.empty() ? 1.0f : total / static_cast<float>(path.size());
}

// Where a column of a row is across a flow `width` wide: from its left bank to its right one.
float column_offset(int column, int columns, float width) {
  return (static_cast<float>(column) / static_cast<float>(columns) - kHalf) * width;
}

bool on_a_bank(int column, int columns) { return column == 0 || column == columns; }

// A river's row: its skirt past the left bank, the surface across, its skirt past the right bank.
void add_river_row(PrimitiveDesc& part, const FlowSample& sample, const FlowState& flow, Vec3 origin) {
  const Vec3 normal = normalize(cross(sample.across, sample.along));
  const float bank = std::max(flow.white, kBankWhite);
  const float skirt = sample.width * kHalf + kSkirtOut;
  const Vec3 down = kUp * kSkirtDrop;
  add_vertex(part,
             {sample.point - sample.across * skirt - down - origin, normal, -skirt, sample.distance, flow.speed, bank});
  for (int column = 0; column <= kAcrossSegments; ++column) {
    const float offset = column_offset(column, kAcrossSegments, sample.width);
    const float white = on_a_bank(column, kAcrossSegments) ? bank : flow.white;
    add_vertex(part,
               {sample.point + sample.across * offset - origin, normal, offset, sample.distance, flow.speed, white});
  }
  add_vertex(part,
             {sample.point + sample.across * skirt - down - origin, normal, skirt, sample.distance, flow.speed, bank});
}

Bounds bounds_of(const MeshDesc& mesh) {
  Bounds bounds;
  for (const PrimitiveDesc& part : mesh.primitives) {
    for (std::size_t i = 0; i + config::kFloatsPerPosition <= part.positions.size(); i += config::kFloatsPerPosition)
      bounds.include(vec3_from(part.positions.data() + i));
  }
  return bounds;
}

// --- Falls --------------------------------------------------------------------------------------

// The arc water thrown off the lip at `lip` follows down to `foot`: it runs evenly across the
// ground as it falls ever faster.
std::vector<FlowPoint> arc_between(Vec3 lip, Vec3 foot, float width) {
  std::vector<FlowPoint> arc;
  const Vec3 run{foot.x - lip.x, 0.0f, foot.z - lip.z};
  const float drop = lip.y - foot.y;
  for (int step = 0; step <= kArcSteps; ++step) {
    const float t = static_cast<float>(step) / static_cast<float>(kArcSteps);
    arc.push_back({lip + run * t - kUp * (drop * t * t), width * (1.0f + kFallSpread * t)});
  }
  return arc;
}

std::vector<FlowPoint> spread_points(const std::vector<Vec3>& points, float width) {
  std::vector<FlowPoint> curve;
  curve.reserve(points.size());
  const float last = static_cast<float>(std::max<std::size_t>(points.size(), kTwoPoints) - 1);
  for (std::size_t i = 0; i < points.size(); ++i)
    curve.push_back({points[i], width * (1.0f + kFallSpread * static_cast<float>(i) / last)});
  return curve;
}

// Which way the water goes over the lip: level, toward the first point past it that is not
// straight under it (none, for a straight drop).
Vec3 lip_direction(const std::vector<Vec3>& points) {
  for (std::size_t i = 1; i < points.size(); ++i) {
    const Vec3 run{points[i].x - points.front().x, 0.0f, points[i].z - points.front().z};
    if (length(run) > kEpsilon) return normalize(run);
  }
  return {};
}

// How wide a sheet is `down` meters under its lip, of a fall `drop` meters high: as wide as a step
// of its profile says, or spreading by itself.
float step_width(const FallShape& fall, const FallStep& step, float drop) {
  if (step.width > 0.0f) return step.width;
  return fall.width * (1.0f + kFallSpread * std::clamp(step.down / std::max(drop, kEpsilon), 0.0f, 1.0f));
}

// The points of a sheet with a profile: its lip, each step (from there, the way the water leaves it)
// and its foot.
std::vector<FlowPoint> profile_points(const FallShape& fall) {
  const Vec3 lip = fall.points.front();
  const Vec3 out = lip_direction(fall.points);
  const float drop = lip.y - fall.points.back().y;
  std::vector<FlowPoint> curve{{lip, fall.width}};
  for (const FallStep& step : fall.profile)
    curve.push_back({lip + out * step.out - kUp * step.down, step_width(fall, step, drop)});
  curve.push_back({fall.points.back(), step_width(fall, {drop, 0.0f, 0.0f}, drop)});
  return curve;
}

// How far a column is from a sheet's edges: 0 at either edge, 1 in its middle.
float from_edges(int column) {
  return 1.0f - std::fabs(kTwo * static_cast<float>(column) / kFallAcrossSegments - 1.0f);
}

// What every row of a sheet shares: its length, the start before its lip, its lip's direction, and
// how solid it still is at its foot.
struct SheetFrame {
  float total = 0.0f;
  float approach = 0.0f;
  Vec3 direction;
  float density = kSheetDensity;
  bool hugs = false;  // it has a profile
};

// How far down from its lip (past where it starts) a sheet has fallen at `distance`: 0 to 1.
float fallen_share(float distance, const SheetFrame& frame) {
  return std::clamp((distance - frame.approach) / std::max(frame.total - frame.approach, kEpsilon), 0.0f, 1.0f);
}

// A repeatable value from -1 to 1 for each whole cell of the edge's noise.
float edge_cell(int cell) {
  std::uint32_t hash = static_cast<std::uint32_t>(cell) * kEdgeHashMultiplier;
  hash ^= hash >> kEdgeHashShift;
  return static_cast<float>(hash & kEdgeHashMask) * kEdgeHashScale * kTwo - 1.0f;
}

// The wander of a side of the sheet, `distance` meters down it: smooth noise from -1 to 1, each side
// its own.
float side_wave(int column, float distance) {
  const bool right = kTwo * static_cast<float>(column) >= static_cast<float>(kFallAcrossSegments);
  const float at = distance * kEdgeCells + (right ? kOtherSideCells : 0.0f);
  const float cell = std::floor(at);
  const float blend = smooth_between(0.0f, 1.0f, at - cell);
  const int first = static_cast<int>(cell);
  return edge_cell(first) + (edge_cell(first + 1) - edge_cell(first)) * blend;
}

// How far in from its edge, at a column `distance` meters down the sheet, it thins out (of its half
// width): wandering down the fall, each side its own way, and more the further it has fallen.
float edge_share(int column, float distance, float fallen) {
  const float share = kEdgeShare * (1.0f + kEdgeWander * side_wave(column, distance)) + kEdgeFray * fallen;
  return std::min(share, kMostEdgeShare);
}

// How far out a column reaches, for each meter it would across a straight-sided sheet: its sides
// reaching in and out down the fall (not yet over the lip, as wide as the water before it), its middle
// staying.
float side_reach(int column, float distance, const SheetFrame& frame) {
  const float over = smooth_between(frame.approach, frame.approach + kBowFade, distance);
  return 1.0f + kSideWander * over * side_wave(column, distance) * (1.0f - from_edges(column));
}

// How much of its crest's bow a sheet keeps `distance` meters along: all of it, but one with a profile
// lies flat along the rock below its lip.
float bow_kept(const SheetFrame& frame, float distance) {
  if (!frame.hugs) return 1.0f;
  return 1.0f - smooth_between(frame.approach, frame.approach + kBowFade, distance);
}

// How solid a sheet is at a column of a row: thinning out toward its ragged edges, breaking up as it
// falls down to its density at its foot, and feathered out into the pool there. (It fades in from
// where it starts on the water by its meters along, in the shader: whole, not broken up, so it
// melts into the river.)
float sheet_body(int column, float distance, const SheetFrame& frame) {
  const float fallen = fallen_share(distance, frame);
  const float foot = smooth_between(0.0f, kFootFeather, frame.total - distance);
  const float edge = smooth_between(0.0f, edge_share(column, distance, fallen), from_edges(column));
  return edge * foot * (1.0f + (frame.density - 1.0f) * fallen);
}

// How a sheet's face is at a column: turned round toward its nearer side and set back behind
// itself (its normal faces out, the way the water leaves the lip), so its sides show its thickness;
// as much as it has bent over the lip (none where it still lies on the river, facing up).
struct SheetSide {
  Vec3 normal;
  Vec3 back;
};
SheetSide sheet_side(int column, float width, Vec3 normal, Vec3 across) {
  const float over = 1.0f - std::fabs(normal.y);
  const float round = (1.0f - smooth_between(0.0f, kSideShare, from_edges(column))) * over;  // 1 at an edge
  const float way = kTwo * static_cast<float>(column) < static_cast<float>(kFallAcrossSegments) ? -1.0f : 1.0f;
  const float turn = kSideTurn * round;
  const float depth = std::min(kSideDepth * width, kMostSideDepth) * round * round;
  return {normalize(normal * std::cos(turn) + across * (way * std::sin(turn))), normal * -depth};
}

float approach_length(float width) { return std::clamp(width * kApproachShare, kShortestApproach, kLongestApproach); }

// A crest bowed out and rounded down at its sides: the sheet's middle ahead of and over its edges,
// so no row of it is a straight bar and its top has no square corners.
Vec3 crest_bow(int column, float width, Vec3 direction) {
  const float middle = from_edges(column);
  const float bowed = middle * (kTwo - middle);
  const float droop = std::min(kEdgeDroop * width, kMostEdgeDroop);
  return direction * (kCrestBow * width * bowed) - kUp * (droop * (1.0f - bowed));
}

void add_sheet_row(PrimitiveDesc& part, const FlowSample& sample, const FallShape& fall, const SheetFrame& frame,
                   Vec3 origin) {
  const Vec3 normal = normalize(cross(sample.across, sample.along));
  const float speed = fall_speed(fall.speed, fall.points.front().y - sample.point.y);
  for (int column = 0; column <= kFallAcrossSegments; ++column) {
    const float offset = column_offset(column, kFallAcrossSegments, sample.width);
    const float reach = offset * side_reach(column, sample.distance, frame);
    const SheetSide side = sheet_side(column, sample.width, normal, sample.across);
    const Vec3 bow = crest_bow(column, sample.width, frame.direction) * bow_kept(frame, sample.distance);
    const Vec3 at = sample.point + sample.across * reach + bow + side.back;
    add_vertex(part,
               {at - origin, side.normal, offset, sample.distance, speed, sheet_body(column, sample.distance, frame)});
  }
}

PrimitiveDesc sheet_part(const FallShape& fall, int material, Vec3 origin) {
  PrimitiveDesc part;
  part.material = material;
  const std::vector<FlowPoint> curve = fall_curve(fall);
  const std::vector<FlowSample> samples =
      fall.profile.empty() ? sample_fall_path(curve, kFallStep) : sample_hugging_path(curve, kFallStep);
  if (samples.empty()) return part;
  const SheetFrame frame{samples.back().distance, approach_length(fall.width), lip_direction(fall.points), fall.density,
                         !fall.profile.empty()};
  for (const FlowSample& sample : samples) add_sheet_row(part, sample, fall, frame, origin);
  add_quads(part, samples.size(), kFallAcrossSegments);
  return part;
}

// The water a sheet starts on before its lip, level (a straight reach, by two points), so the sheet
// bends over the lip in a round curve instead of turning a corner (none for a straight drop, which
// has no way to come from).
std::vector<FlowPoint> with_approach(std::vector<FlowPoint> curve, Vec3 direction, float width) {
  if (curve.empty() || length(direction) <= kEpsilon) return curve;
  const Vec3 reach = direction * approach_length(width);
  const Vec3 lip = curve.front().point + kUp * kApproachLift;
  const float lip_width = curve.front().width;
  curve.insert(curve.begin(), {{lip - reach, lip_width}, {lip - reach * kHalf, lip_width}});
  return curve;
}

// The points a sheet's curve runs through: its profile's, the arc thrown off its lip (for only a lip
// and a foot), or its own.
std::vector<FlowPoint> sheet_points(const FallShape& fall) {
  if (!fall.profile.empty()) return profile_points(fall);
  if (fall.points.size() == kTwoPoints) return arc_between(fall.points.front(), fall.points.back(), fall.width);
  return spread_points(fall.points, fall.width);
}

// --- Pools --------------------------------------------------------------------------------------

// How far a pool reaches at `angle`, for each meter of its radius: a round blob, never a circle.
float pool_reach(float angle) {
  return 1.0f + kFirstLobeDepth * std::sin(kFirstLobes * angle) +
         kSecondLobeDepth * std::sin(kSecondLobes * angle + kSecondLobeTurn);
}

float segment_angle(int segment) { return kFullTurn * static_cast<float>(segment) / kPoolSegments; }

// Where something stands in a pool, from its middle (level), along each way it does; none along the
// others (kNoPoolStop: no point).
struct PoolStops {
  std::vector<float> along;  // meters out each way (FallShape::pool_stops)
  std::vector<Vec3> points;
};

PoolStops pool_stops_of(const std::vector<float>& along) {
  PoolStops stops{along, {}};
  for (std::size_t way = 0; way < along.size(); ++way)
    stops.points.push_back(pool_direction(static_cast<int>(way)) * along[way]);
  return stops;
}

bool stands(float along) { return along < kNoPoolStop; }

// Whether the ways `way` and the next both meet something: the line between their points is its edge.
bool edge_between(const PoolStops& stops, std::size_t way) {
  return way + 1 < stops.along.size() && stands(stops.along[way]) && stands(stops.along[way + 1]);
}

float distance_to_segment(Vec3 point, Vec3 from, Vec3 to) {
  const Vec3 run = to - from;
  const float t = std::clamp(dot(point - from, run) / std::max(dot(run, run), kEpsilon), 0.0f, 1.0f);
  return length(point - (from + run * t));
}

// How far a point of the pool (from its middle) is from what stands in it: its nearest edge (or
// stand-alone point); kNoPoolStop for none.
float distance_to_stops(Vec3 offset, const PoolStops& stops) {
  float nearest = kNoPoolStop;
  for (std::size_t way = 0; way < stops.points.size(); ++way) {
    if (!stands(stops.along[way])) continue;
    const Vec3 to = edge_between(stops, way) ? stops.points[way + 1] : stops.points[way];
    nearest = std::min(nearest, distance_to_segment(offset, stops.points[way], to));
  }
  return nearest;
}

float stop_at(const std::vector<float>& stops, int segment) {
  return segment < static_cast<int>(stops.size()) ? stops[static_cast<std::size_t>(segment)] : kNoPoolStop;
}

// How much of a pool's foam is left at `offset` from its middle: none past what stands in it that
// way, fading in from what stands nearest over kPoolMeets meters (wider and narrower round the pool,
// so its edge is ragged, but the same for all of the middle's vertices), all of it far from anything.
float before_stops(Vec3 offset, const PoolStops& stops, int segment) {
  if (length(offset) >= stop_at(stops.along, segment)) return 0.0f;
  const float angle = std::atan2(offset.z, offset.x);  // 0 in the very middle, whichever way it is from
  const float fade = kPoolMeets * (1.0f + kPoolMeetsWobble * std::sin(kPoolMeetsWaves * angle));
  return smooth_between(0.0f, fade, distance_to_stops(offset, stops));
}

// A vertex `out` of the way from the pool's middle to its rim: white in its middle, none at its rim
// nor where something stands in it.
void add_pool_vertex(PrimitiveDesc& part, float out, int segment, float pool, Vec3 middle, const PoolStops& stops) {
  const float angle = segment_angle(segment);
  const float radius = out * pool * pool_reach(angle);
  const Vec3 offset{std::cos(angle) * radius, 0.0f, std::sin(angle) * radius};
  const float white = (1.0f - smooth_between(kPoolCore, 1.0f, out)) * before_stops(offset, stops, segment);
  add_vertex(part, {middle + offset, kUp, offset.x, offset.z, kPoolSpeed * (1.0f - out), white});
}

// The pool's rings (its middle first, as a ring of no radius), and the quads between them.
PrimitiveDesc pool_part(const FallShape& fall, int material, Vec3 middle) {
  PrimitiveDesc part;
  part.material = material;
  const PoolStops stops = pool_stops_of(fall.pool_stops);
  for (int ring = 0; ring <= kPoolRings; ++ring) {
    const float out = static_cast<float>(ring) / static_cast<float>(kPoolRings);
    for (int segment = 0; segment <= kPoolSegments; ++segment)
      add_pool_vertex(part, out, segment, fall.pool, middle, stops);
  }
  add_quads(part, kPoolRings + 1, kPoolSegments);
  return part;
}

// A basin's vertex `out` of the way to its rim (past 1: its skirt, sunk under the bank).
void add_basin_vertex(PrimitiveDesc& part, float out, float angle, float basin, Vec3 middle) {
  const float radius = out * basin * pool_reach(angle);
  const Vec3 offset{std::cos(angle) * radius, out > 1.0f ? -kSkirtDrop : 0.0f, std::sin(angle) * radius};
  add_vertex(part, {middle + offset, kUp, offset.x, offset.z, kBasinSpeed * std::max(1.0f - out, 0.0f), 0.0f});
}

// The basin's rings (its middle first, as a ring of no radius), its skirt, and the quads between.
PrimitiveDesc basin_part(float basin, int material, Vec3 middle) {
  PrimitiveDesc part;
  part.material = material;
  for (int ring = 0; ring < kBasinRows; ++ring) {
    const float out = ring > kBasinRings ? 1.0f + kBasinSkirt : static_cast<float>(ring) / kBasinRings;
    for (int segment = 0; segment <= kPoolSegments; ++segment)
      add_basin_vertex(part, out, segment_angle(segment), basin, middle);
  }
  add_quads(part, kBasinRows, kPoolSegments);
  return part;
}

}  // namespace

FlowState river_flow(const RiverShape& river, const FlowSample& sample, float mean) {
  const float narrows = std::clamp(mean / std::max(sample.width, kEpsilon), kNarrowest, kWidest);
  const float speed = std::min(river.speed * (1.0f + kSlopeSpeedGain * sample.drop) * narrows, kMostFlowSpeed);
  const float steep = smooth_between(kWhiteSlopeStart, kWhiteSlopeFull, sample.drop);
  const float fast = smooth_between(kWhiteSpeedStart, kWhiteSpeedFull, speed);
  return {speed, std::clamp(river.foam + std::max(steep, fast), 0.0f, 1.0f)};
}

MeshDesc river_mesh(const std::string& name, const RiverShape& river, int material, Vec3 origin) {
  MeshDesc mesh;
  mesh.name = name;
  const float step = std::clamp(path_width(river.path) * kRiverStepShare, kShortestRiverStep, kLongestRiverStep);
  const std::vector<FlowSample> samples = sample_flow_path(river.path, step);
  PrimitiveDesc part;
  part.material = material;
  const float mean = mean_width(samples);
  for (const FlowSample& sample : samples) add_river_row(part, sample, river_flow(river, sample, mean), origin);
  add_quads(part, samples.size(), kAcrossSegments + kSkirtColumns);
  mesh.primitives.push_back(std::move(part));
  mesh.bounds = bounds_of(mesh);
  return mesh;
}

std::vector<FlowPoint> fall_curve(const FallShape& fall) {
  if (fall.points.size() < kLeastFlowPoints) return {};
  return with_approach(sheet_points(fall), lip_direction(fall.points), fall.width);
}

bool falls_away(const std::vector<Vec3>& points) { return length(lip_direction(points)) > kEpsilon; }

Vec3 pool_direction(int index) {
  const float angle = segment_angle(index);
  return {std::cos(angle), 0.0f, std::sin(angle)};
}

Vec3 pool_middle(const FallShape& fall) { return fall.points.back() + kUp * kPoolLift; }

float fall_speed(float speed, float drop) { return std::sqrt(speed * speed + kTwo * kGravity * std::max(drop, 0.0f)); }

MeshDesc fall_mesh(const std::string& name, const FallShape& fall, int sheet, int pool, Vec3 origin) {
  MeshDesc mesh;
  mesh.name = name;
  mesh.primitives.push_back(sheet_part(fall, sheet, origin));
  if (fall.pool > 0.0f && !fall.points.empty())
    mesh.primitives.push_back(pool_part(fall, pool, pool_middle(fall) - origin));
  mesh.bounds = bounds_of(mesh);
  return mesh;
}

MaterialDesc flowing_material(const std::string& name, WaterFlow flow, const FlowLook& look) {
  MaterialDesc material;
  material.name = name;
  material.base_color = look.color;
  material.roughness = kFlowRoughness;
  material.double_sided = true;
  material.water.enabled = true;
  material.water.flow = flow;
  material.water.wave_height = look.ripple;
  material.water.wavelength = look.ripple_length;
  material.water.absorption = look.absorption;
  material.water.foam_width = kFlowFoamWidth;
  return material;
}

MaterialDesc sheet_material(const std::string& name, const FallShape& fall, const FlowLook& look) {
  MaterialDesc material = flowing_material(name, WaterFlow::Fall, look);
  material.water.aeration = fall.aeration;
  material.water.wet = fall.wet;
  material.water.ropes = fall.ropes;
  return material;
}

void add_basin(MeshDesc& mesh, float radius, int material, Vec3 middle) {
  if (radius <= 0.0f) return;
  // First: a mesh's parts draw in order, and water draws all it lets through itself, so the sheet
  // and the pool must come after it, over it.
  mesh.primitives.insert(mesh.primitives.begin(), basin_part(radius, material, middle - kUp * kBasinSink));
  mesh.bounds = bounds_of(mesh);
}

bool water_layer(WaterFlow flow) { return flow == WaterFlow::Fall || flow == WaterFlow::Pool; }

}  // namespace redgem
