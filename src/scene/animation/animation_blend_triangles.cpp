#include "scene/animation/animation_blend_triangles.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <utility>

#include "scene/animation/animation_blend_grid.hpp"

namespace redgem {
namespace {

struct Spot {
  double x = 0.0;
  double y = 0.0;
};

// A triangle whose corners sit this close to one line (in the points' box made 1 by 1) is none.
constexpr double kLeastTwiceArea = 1e-9;
// A point this far outside a triangle (of its weights) still counts as in it: on its edge.
constexpr double kEdgeTolerance = 1e-9;
// An edge is turned only when the far point is this clearly inside the circle (in the box made 1
// by 1): nearly on it, either way is as good, and a turn back and forth never ends.
constexpr double kClearlyInside = 1e-12;
constexpr std::size_t kCorners = kBlendCorners;

double turn(Spot a, Spot b, Spot c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

double squared(double v) { return v * v; }

// How far `d` is inside the circle through a, b and c (counterclockwise): above 0 inside.
double in_circle(Spot a, Spot b, Spot c, Spot d) {
  const double ax = a.x - d.x, ay = a.y - d.y, bx = b.x - d.x, by = b.y - d.y, cx = c.x - d.x, cy = c.y - d.y;
  return (squared(ax) + squared(ay)) * (bx * cy - cx * by) - (squared(bx) + squared(by)) * (ax * cy - cx * ay) +
         (squared(cx) + squared(cy)) * (ax * by - bx * ay);
}

double span_of(double low, double high) { return high > low ? high - low : 1.0; }

// The points in a box made 1 by 1 (which leaves which triangle holds what as it was).
std::vector<Spot> spots_of(const std::vector<AnimationGraphPoint>& points) {
  double low_x = std::numeric_limits<double>::max(), low_y = low_x, high_x = -low_x, high_y = -low_x;
  for (const AnimationGraphPoint& point : points) {
    low_x = std::min<double>(low_x, point.threshold), high_x = std::max<double>(high_x, point.threshold);
    low_y = std::min<double>(low_y, point.second_threshold), high_y = std::max<double>(high_y, point.second_threshold);
  }
  std::vector<Spot> spots;
  spots.reserve(points.size());
  for (const AnimationGraphPoint& point : points)
    spots.push_back({(point.threshold - low_x) / span_of(low_x, high_x),
                     (point.second_threshold - low_y) / span_of(low_y, high_y)});
  return spots;
}

using Edge = std::pair<std::size_t, std::size_t>;

Edge edge(std::size_t a, std::size_t b) { return a < b ? Edge{a, b} : Edge{b, a}; }

// How many of `triangles` have each edge.
std::map<Edge, int> edge_counts(const std::vector<BlendTriangle>& triangles) {
  std::map<Edge, int> counts;
  for (const BlendTriangle& t : triangles) {
    for (std::size_t i = 0; i < kCorners; ++i) ++counts[edge(t[i], t[(i + 1) % kCorners])];
  }
  return counts;
}

// The triangulation as it grows: its triangles (counterclockwise) and the corners round it
// (counterclockwise), over the spots.
struct Mesh {
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const std::vector<Spot>& spots;
  std::vector<BlendTriangle> triangles;
  std::vector<std::size_t> hull;
};

double turn_of(const Mesh& mesh, std::size_t a, std::size_t b, std::size_t c) {
  return turn(mesh.spots[a], mesh.spots[b], mesh.spots[c]);
}

BlendTriangle counterclockwise(const Mesh& mesh, std::size_t a, std::size_t b, std::size_t c) {
  return turn_of(mesh, a, b, c) < 0.0 ? BlendTriangle{a, c, b} : BlendTriangle{a, b, c};
}

void add_triangle(Mesh& mesh, std::size_t a, std::size_t b, std::size_t c) {
  mesh.triangles.push_back(counterclockwise(mesh, a, b, c));
}

// The first spots in order up to the first one off their line: a fan from it to each step along
// the line. False when every spot is on one line.
bool start_mesh(Mesh& mesh, const std::vector<std::size_t>& order, std::size_t& next) {
  next = kCorners - 1;  // (the third spot: the first that may be off the line of the first two)
  while (next < order.size() && std::abs(turn_of(mesh, order[0], order[1], order[next])) <= kLeastTwiceArea) ++next;
  if (next == order.size()) return false;
  for (std::size_t i = 0; i + 1 < next; ++i) add_triangle(mesh, order[i], order[i + 1], order[next]);
  mesh.hull.assign(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(next) + 1);
  if (turn_of(mesh, order[0], order[next - 1], order[next]) < 0.0) std::reverse(mesh.hull.begin(), mesh.hull.end());
  ++next;
  return true;
}

// Whether the hull's edge from corner `at` (round the hull) to the next has `spot` outside it,
// however little (the next spot in order is a corner of the hull round it, never on an edge).
bool sees(const Mesh& mesh, std::size_t at, std::size_t spot) {
  const std::size_t count = mesh.hull.size();
  return turn_of(mesh, mesh.hull[at % count], mesh.hull[(at + 1) % count], spot) < 0.0;
}

// The first edge of the run of hull edges `spot` sees (they follow each other round the hull);
// none only if rounding put it on the hull's edge.
std::optional<std::size_t> first_seen(const Mesh& mesh, std::size_t spot) {
  const std::size_t count = mesh.hull.size();
  for (std::size_t at = 0; at < count; ++at) {
    if (sees(mesh, at, spot) && !sees(mesh, at + count - 1, spot)) return at;
  }
  return std::nullopt;
}

// A spot past all the mesh's (the next in order of x, then y, is outside it): a triangle on each
// hull edge it sees, and the hull goes round it. False when it sees none.
bool add_outside(Mesh& mesh, std::size_t spot) {
  const std::optional<std::size_t> first = first_seen(mesh, spot);
  if (!first) return false;
  const std::size_t count = mesh.hull.size();
  std::size_t last = *first;
  for (; last < *first + count && sees(mesh, last, spot); ++last)
    add_triangle(mesh, mesh.hull[last % count], mesh.hull[(last + 1) % count], spot);
  std::vector<std::size_t> hull = {spot};
  for (std::size_t at = last; at <= *first + count; ++at) hull.push_back(mesh.hull[at % count]);
  mesh.hull = std::move(hull);
  return true;
}

std::vector<std::size_t> sweep_order(const std::vector<Spot>& spots) {
  std::vector<std::size_t> order(spots.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    return spots[a].x != spots[b].x ? spots[a].x < spots[b].x : spots[a].y < spots[b].y;
  });
  return order;
}

// The corner of `t` that is not on the edge (a, b).
std::size_t opposite(const BlendTriangle& t, std::size_t a, std::size_t b) {
  const auto found = std::find_if(t.begin(), t.end(), [&](std::size_t corner) { return corner != a && corner != b; });
  return *found;
}

bool has_edge(const BlendTriangle& t, std::size_t a, std::size_t b) {
  return std::find(t.begin(), t.end(), a) != t.end() && std::find(t.begin(), t.end(), b) != t.end();
}

std::optional<std::size_t> neighbour(const Mesh& mesh, std::size_t one, std::size_t a, std::size_t b) {
  for (std::size_t other = 0; other < mesh.triangles.size(); ++other) {
    if (other != one && has_edge(mesh.triangles[other], a, b)) return other;
  }
  return std::nullopt;
}

bool circle_holds(const Mesh& mesh, const BlendTriangle& t, std::size_t d) {
  const auto [a, b, c] = t;
  return in_circle(mesh.spots[a], mesh.spots[b], mesh.spots[c], mesh.spots[d]) > kClearlyInside;
}

// Whether the four-sided shape of the triangles (a, b, c) and (b, a, d) is convex: its other
// diagonal, from c to d, then crosses the edge.
bool convex_across(const Mesh& mesh, std::size_t a, std::size_t b, std::size_t c, std::size_t d) {
  return turn_of(mesh, c, d, a) * turn_of(mesh, c, d, b) < 0.0;
}

// The two triangles on each side of edge (a, b) of triangle `one` turn into the two on the other
// diagonal when the far corner is clearly inside `one`'s circle (Lawson's flip, toward Delaunay's).
bool flip(Mesh& mesh, std::size_t one, std::size_t a, std::size_t b) {
  const std::optional<std::size_t> other = neighbour(mesh, one, a, b);
  if (!other) return false;
  const std::size_t c = opposite(mesh.triangles[one], a, b);
  const std::size_t d = opposite(mesh.triangles[*other], a, b);
  if (!circle_holds(mesh, mesh.triangles[one], d) || !convex_across(mesh, a, b, c, d)) return false;
  mesh.triangles[one] = counterclockwise(mesh, c, a, d);
  mesh.triangles[*other] = counterclockwise(mesh, c, d, b);
  return true;
}

bool flip_any(Mesh& mesh) {
  for (std::size_t one = 0; one < mesh.triangles.size(); ++one) {
    const BlendTriangle t = mesh.triangles[one];
    for (std::size_t i = 0; i < kCorners; ++i) {
      if (flip(mesh, one, t[i], t[(i + 1) % kCorners])) return true;
    }
  }
  return false;
}

// Flips until no edge wants one: each makes the triangles rounder, so it ends; past as many
// flips as there are pairs of triangles, rounding errors are taken to go round in a circle.
void make_delaunay(Mesh& mesh) {
  const std::size_t most = mesh.triangles.size() * mesh.triangles.size();
  for (std::size_t flips = 0; flips < most && flip_any(mesh); ++flips) {
  }
}

// Swept in order of x (each spot added outside the mesh so far, so no triangle ever overlaps
// another), then turned toward Delaunay's (rounder triangles). Corners lowest first; none when a
// spot would be left out of them.
std::vector<BlendTriangle> triangulate(const std::vector<Spot>& spots) {
  Mesh mesh{spots, {}, {}};
  const std::vector<std::size_t> order = sweep_order(spots);
  std::size_t next = 0;
  if (spots.size() < kCorners || !start_mesh(mesh, order, next)) return {};
  for (; next < order.size(); ++next) {
    if (!add_outside(mesh, order[next])) return {};
  }
  make_delaunay(mesh);
  for (BlendTriangle& t : mesh.triangles) std::sort(t.begin(), t.end());
  return std::move(mesh.triangles);
}

bool same_place(const AnimationGraphPoint& a, const AnimationGraphPoint& b) {
  return a.threshold == b.threshold && a.second_threshold == b.second_threshold;
}

bool any_twice(const std::vector<AnimationGraphPoint>& points) {
  for (std::size_t i = 0; i < points.size(); ++i) {
    if (std::any_of(points.begin() + static_cast<std::ptrdiff_t>(i) + 1, points.end(),
                    [&](const AnimationGraphPoint& other) { return same_place(points[i], other); }))
      return true;
  }
  return false;
}

std::vector<BlendEdge> outline_of(const std::vector<BlendTriangle>& triangles) {
  std::vector<BlendEdge> outline;
  for (const auto& [rim, count] : edge_counts(triangles)) {
    if (count == 1) outline.push_back({rim.first, rim.second});
  }
  return outline;
}

Spot spot_of(const CompiledAnimationState& state, std::size_t index) {
  return {state.points[index].threshold, state.points[index].second_threshold};
}

struct Weights {
  double a = 0.0;
  double b = 0.0;
  double c = 0.0;
};

bool inside(const Weights& w) { return w.a >= -kEdgeTolerance && w.b >= -kEdgeTolerance && w.c >= -kEdgeTolerance; }

// Where `p` is in the triangle, as the share of each corner (negative outside it).
Weights weights_in(const CompiledAnimationState& state, const BlendTriangle& t, Spot p) {
  const auto [first, second, third] = t;
  const Spot a = spot_of(state, first), b = spot_of(state, second), c = spot_of(state, third);
  const double whole = turn(a, b, c);
  const double wa = turn(p, b, c) / whole;
  const double wb = turn(a, p, c) / whole;
  return {wa, wb, 1.0 - wa - wb};
}

struct Nearest {
  const BlendEdge* edge = nullptr;
  double along = 0.0;                                         // from its lower point (0) to its higher (1)
  double distance = std::numeric_limits<double>::infinity();  // squared
};

Nearest nearest_on(const CompiledAnimationState& state, const BlendEdge& rim, Spot p) {
  const Spot a = spot_of(state, rim.from), b = spot_of(state, rim.to);
  const double dx = b.x - a.x, dy = b.y - a.y;
  const double along = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (squared(dx) + squared(dy)), 0.0, 1.0);
  return {&rim, along, squared(a.x + along * dx - p.x) + squared(a.y + along * dy - p.y)};
}

std::vector<AnimationGraphSample> outline_samples(const CompiledAnimationState& state, Spot p, double phase) {
  Nearest best;
  for (const BlendEdge& rim : state.outline) {
    const Nearest here = nearest_on(state, rim, p);
    if (here.distance < best.distance) best = here;
  }
  std::vector<AnimationGraphSample> result;
  add_blend_sample(result, state, best.edge->from, 1.0 - best.along, phase);
  add_blend_sample(result, state, best.edge->to, best.along, phase);
  return result;
}

std::vector<AnimationGraphSample> corner_samples(const CompiledAnimationState& state, const BlendTriangle& t,
                                                 const Weights& w, double phase) {
  const double a = std::max(w.a, 0.0), b = std::max(w.b, 0.0), c = std::max(w.c, 0.0);
  const double sum = a + b + c;
  const auto [first, second, third] = t;
  std::vector<AnimationGraphSample> result;
  add_blend_sample(result, state, first, a / sum, phase);
  add_blend_sample(result, state, second, b / sum, phase);
  add_blend_sample(result, state, third, c / sum, phase);
  return result;
}

}  // namespace

bool compile_blend_triangles(CompiledAnimationState& state) {
  if (any_twice(state.points)) return false;
  state.triangles = triangulate(spots_of(state.points));
  state.outline = outline_of(state.triangles);
  return !state.triangles.empty();
}

std::vector<AnimationGraphSample> triangle_samples(const CompiledAnimationState& state, float first, float second,
                                                   double phase) {
  const Spot p{first, second};
  for (const BlendTriangle& t : state.triangles) {
    const Weights w = weights_in(state, t, p);
    if (inside(w)) return corner_samples(state, t, w, phase);
  }
  return outline_samples(state, p, phase);
}

}  // namespace redgem
