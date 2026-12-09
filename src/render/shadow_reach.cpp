#include "render/shadow_reach.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace redgem::render_math {
namespace {

constexpr float kStraightAtTheSky = 0.99f;  // a sun this close to straight up takes +X to lay out its plane
constexpr int kCornersAPlane = 4;
constexpr std::array<float, kCornersAPlane> kRightSigns{-1.0f, 1.0f, 1.0f, -1.0f};
constexpr std::array<float, kCornersAPlane> kUpSigns{-1.0f, -1.0f, 1.0f, 1.0f};
constexpr std::size_t kTurnPoints = 2;      // a chain turns only once it has two points
constexpr std::size_t kOutlineCorners = 3;  // an outline with fewer has no inside

// A point across the sun's view, meters along the plane's axes.
struct SunPoint {
  float across = 0.0f;
  float up = 0.0f;
};

bool operator<(SunPoint a, SunPoint b) { return a.across < b.across || (a.across == b.across && a.up < b.up); }

// Twice the area `o`, `a`, `b` span: positive when they turn counterclockwise.
float turn(SunPoint o, SunPoint a, SunPoint b) {
  return (a.across - o.across) * (b.up - o.up) - (a.up - o.up) * (b.across - o.across);
}

// The four corners `distance` meters along the view.
void add_plane(std::array<Vec3, kViewCorners>& corners, const ViewVolume& volume, float distance, std::size_t first) {
  const Vec3 right = normalize(cross(volume.forward, volume.up));
  const Vec3 up = cross(right, normalize(volume.forward));
  const float half_height = volume.tan_half_fov * distance;
  const float half_width = half_height * volume.aspect;
  const Vec3 middle = volume.position + normalize(volume.forward) * distance;
  for (std::size_t i = 0; i < kCornersAPlane; ++i) {
    corners[first + i] = middle + right * (kRightSigns[i] * half_width) + up * (kUpSigns[i] * half_height);
  }
}

// An axis across the sun's view: any direction square to the light.
Vec3 across_axis(Vec3 to_sun) {
  const Vec3 helper = std::fabs(to_sun.y) < kStraightAtTheSky ? Vec3::up() : Vec3::right();
  return normalize(cross(helper, to_sun));
}

// Adds `point` to a chain of the outline, dropping the points it leaves inside (`floor`: the points
// before the chain began).
void extend_chain(std::vector<SunPoint>& chain, std::size_t floor, SunPoint point) {
  while (chain.size() >= floor + kTurnPoints && turn(chain[chain.size() - kTurnPoints], chain.back(), point) <= 0.0f) {
    chain.pop_back();
  }
  chain.push_back(point);
}

// The convex outline around the points, counterclockwise (Andrew's monotone chain).
std::vector<SunPoint> outline_of(std::array<SunPoint, kViewCorners> points) {
  std::sort(points.begin(), points.end());
  std::vector<SunPoint> outline;
  for (const SunPoint point : points) extend_chain(outline, 0, point);
  const std::size_t lower = outline.size() - 1;
  for (auto point = points.rbegin() + 1; point != points.rend(); ++point) extend_chain(outline, lower, *point);
  outline.pop_back();  // (the first point again)
  return outline;
}

// The side from `a` to `b` of a counterclockwise outline, facing out.
ReachEdge edge_of(SunPoint a, SunPoint b) {
  const float dx = b.across - a.across;
  const float dy = b.up - a.up;
  const float span = std::sqrt(dx * dx + dy * dy);
  const ReachEdge edge{dy / span, -dx / span, 0.0f};
  return {edge.across, edge.up, edge.across * a.across + edge.up * a.up};
}

// Meters a point is out past each side, the farthest (negative: inside by as much).
float farthest_out(const ShadowReach& reach, Vec3 point) {
  const float x = dot(point, reach.across);
  const float y = dot(point, reach.up);
  float out = std::numeric_limits<float>::lowest();
  for (int i = 0; i < reach.edge_count; ++i) {
    const ReachEdge& edge = reach.edges[static_cast<std::size_t>(i)];
    out = std::max(out, edge.across * x + edge.up * y - edge.offset);
  }
  return out;
}

}  // namespace

std::array<Vec3, kViewCorners> view_corners(const ViewVolume& volume) {
  std::array<Vec3, kViewCorners> corners{};
  add_plane(corners, volume, volume.near, 0);
  add_plane(corners, volume, volume.far, kCornersAPlane);
  return corners;
}

ShadowReach shadow_reach_of(const std::array<Vec3, kViewCorners>& corners, Vec3 to_sun, float margin) {
  ShadowReach reach{true, across_axis(to_sun), {}, {}, 0, margin};
  reach.up = cross(to_sun, reach.across);
  std::array<SunPoint, kViewCorners> points{};
  for (std::size_t i = 0; i < corners.size(); ++i)
    points[i] = {dot(corners[i], reach.across), dot(corners[i], reach.up)};
  const std::vector<SunPoint> outline = outline_of(points);
  if (outline.size() < kOutlineCorners) return {};  // (a view with no width: every caster counts)
  for (std::size_t i = 0; i < outline.size(); ++i)
    reach.edges[i] = edge_of(outline[i], outline[(i + 1) % outline.size()]);
  reach.edge_count = static_cast<int>(outline.size());
  return reach;
}

bool casts_into_view(const ShadowReach& reach, Vec3 center, float radius) {
  return !reach.limited || farthest_out(reach, center) <= radius + reach.margin;
}

bool wholly_in_reach(const ShadowReach& reach, Vec3 center, float radius) {
  return !reach.limited || farthest_out(reach, center) + radius <= reach.margin;
}

}  // namespace redgem::render_math
