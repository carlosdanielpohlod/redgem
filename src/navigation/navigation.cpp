#include "navigation/navigation.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/stopwatch.hpp"
#include "navigation/nav_path.hpp"
#include "navigation/nav_queries.hpp"

namespace redgem {
namespace {

// How far above the level's highest point (and below its lowest) the rays of a bake start (and end).
constexpr float kRayHeadroom = 1.0f;
constexpr double kMillisecondsPerSecond = 1000.0;

std::vector<Vec3> positions(const NavGrid& grid, const std::vector<NavGrid::Node>& nodes) {
  std::vector<Vec3> points;
  points.reserve(nodes.size());
  for (const NavGrid::Node node : nodes) points.push_back(grid.position(node));
  return points;
}

// The obstacles a path goes around: all but those its goal is beside (a character sent next to one
// goes there).
std::vector<NavObstacle> clear_of(Vec3 goal, const std::vector<NavObstacle>& obstacles, const NavSettings& settings) {
  std::vector<NavObstacle> kept;
  for (const NavObstacle& obstacle : obstacles) {
    if (nav_obstacle_depth(goal, obstacle, settings.agent_radius, settings.agent_height) <= 0.0f) {
      kept.push_back(obstacle);
    }
  }
  return kept;
}

}  // namespace

NavBakeJob::NavBakeJob(const PhysicsWorld& physics, const NavSettings& settings)
    : started_(steady_seconds()),
      settings_(settings),
      area_(physics.static_bounds()),
      shape_(nav_grid_shape(area_, settings_)),
      probe_(physics, settings_, shape_.cell_size, area_.max.y + kRayHeadroom, area_.min.y - kRayHeadroom),
      bake_(shape_, settings_, probe_) {
  seconds_ = steady_seconds() - started_;
}

bool NavBakeJob::advance(const FrameBudget& budget) {
  const double started = steady_seconds();
  ++frames_;
  // One column each frame at least, however little time is left, so that the bake does end.
  while (bake_.step() && !budget.spent()) {
  }
  seconds_ += steady_seconds() - started;
  return bake_.done();
}

NavGrid NavBakeJob::finish(NavBakeReport& report) {
  const double started = steady_seconds();
  if (!bake_.done()) ++frames_;  // (the columns left are probed in this frame)
  NavGrid grid = bake_.finish();
  seconds_ += steady_seconds() - started;
  report.columns = shape_.column_count();
  report.cells = grid.node_count();
  report.cell_size = shape_.cell_size;
  report.cells_enlarged = shape_.cell_size > settings_.cell_size;
  report.milliseconds = seconds_ * kMillisecondsPerSecond;
  report.frames = std::max(frames_, 1);
  return grid;
}

const NavBakeReport& Navigation::bake(const PhysicsWorld& physics) {
  NavBakeJob job(physics, settings_);
  NavBakeReport report;
  NavGrid grid = job.finish(report);
  return adopt(std::move(grid), report);
}

const NavBakeReport& Navigation::adopt(NavGrid grid, const NavBakeReport& report) {
  grid_ = std::move(grid);
  report_ = report;
  return report_;
}

const NavGrid& Navigation::grid() const {
  static const NavGrid kNothing;
  return grid_ ? *grid_ : kNothing;
}

std::optional<std::vector<Vec3>> Navigation::path(Vec3 from, Vec3 to, const std::vector<NavObstacle>& around) const {
  const NavGrid& walked = grid();
  const std::optional<NavGrid::Node> start = nearest_nav_node(walked, from);
  const std::optional<NavGrid::Node> goal = nearest_nav_node(walked, to);
  if (!start) return std::nullopt;
  if (!goal) return std::nullopt;
  const NavBlocked blocked(walked, clear_of(walked.position(*goal), around, settings_), settings_.agent_radius,
                           settings_.agent_height);
  const NavGridPath found = find_nav_path(walked, *start, *goal, nav::kMaxSearchNodes, blocked);
  if (found.status != NavPathStatus::Found) return std::nullopt;
  return positions(walked, pull_straight(walked, found.nodes, blocked));
}

Vec3 Navigation::steer(const SteeringAgent& agent, const std::vector<SteeringObstacle>& others) const {
  if (!walkable(agent.position)) return redgem::steer(agent, others);  // off the grid: anywhere goes
  const VelocityCheck stays_on = [this, &agent](Vec3 velocity) {
    return walks_on(agent.position, velocity * nav::kSteeringLookahead);
  };
  return redgem::steer(agent, others, stays_on);
}

bool Navigation::walks_on(Vec3 from, Vec3 offset) const {
  const float cell = grid().shape().cell_size;
  const int steps = std::min(nav::kMostSteeringChecks, static_cast<int>(std::ceil(length(offset) / cell)));
  for (int step = 1; step <= steps; ++step) {
    if (!walkable(from + offset * (static_cast<float>(step) / static_cast<float>(steps)))) return false;
  }
  return true;
}

std::optional<Vec3> Navigation::nearest(Vec3 point) const {
  const std::optional<NavGrid::Node> node = nearest_nav_node(grid(), point);
  if (!node) return std::nullopt;
  return grid().position(*node);
}

bool Navigation::walkable(Vec3 point) const { return on_nav_grid(grid(), point, settings_.agent_height); }

}  // namespace redgem
