#include "project/runtime_motion_query.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

#include "navigation/nav_queries.hpp"
#include "navigation/navigation.hpp"
#include "physics/body_config.hpp"
#include "project/runtime_query.hpp"
#include "project/scene_text.hpp"

namespace redgem::tools {
namespace {

constexpr int kSecondsDecimals = 2;
constexpr int kMillisecondsDecimals = 1;

std::string point_text(Vec3 point) { return vector_text(point, kListDecimals); }
std::string meters(float value) { return number_text(value, kListDecimals) + " m"; }
std::string seconds(float value) { return number_text(value, kSecondsDecimals) + " s"; }

// The running scene's navigation, its grid baked first when no bake happened yet (as the scripts'
// first question bakes it); `baked_now` says when this one did.
// No bake happened yet, and the engine can bake one now.
bool bake_due(const ScriptContext& context) {
  return !context.navigation->baked() && static_cast<bool>(context.bake_navigation);
}

const Navigation& navigation_of(Engine& engine, bool& baked_now) {
  ScriptContext& context = engine.script_context();
  if (context.navigation == nullptr) throw std::invalid_argument("the game has no navigation running");
  baked_now = bake_due(context);
  if (baked_now) context.bake_navigation();
  return *context.navigation;
}

std::string baked_note(bool baked_now) { return baked_now ? "the navigation grid was baked for this answer\n" : ""; }

float walked(const std::vector<Vec3>& points) {
  float total = 0.0f;
  for (std::size_t at = 1; at < points.size(); ++at) total += length(points[at] - points[at - 1]);
  return total;
}

std::string way_text(const std::vector<Vec3>& points) {
  std::string text = "a way of " + std::to_string(points.size()) + " points, " + meters(walked(points)) + " long:\n";
  const std::size_t shown = std::min(points.size(), kMostPathPoints);
  for (std::size_t at = 0; at < shown; ++at) text += "  " + point_text(points[at]) + "\n";
  if (points.size() > shown)
    text += "  and " + std::to_string(points.size() - shown) + " more points, ending at " + point_text(points.back()) +
            "\n";
  return text;
}

// Where the walkable ground nearest a point is, or that there is none near it.
std::string nearest_text(const Navigation& navigation, const char* name, Vec3 point) {
  const std::optional<Vec3> nearest = navigation.nearest(point);
  if (!nearest) return std::string(name) + " has nothing walkable within " + meters(nav::kNearestReach) + "\n";
  return std::string(name) + "'s nearest walkable point is " + point_text(*nearest) + "\n";
}

std::string path(Engine& engine, const mcp::Json& args) {
  const Vec3 from = point_argument(args, "from");
  const Vec3 to = point_argument(args, "to");
  bool baked_now = false;
  const Navigation& navigation = navigation_of(engine, baked_now);
  const auto way = navigation.path(from, to);
  if (way) return baked_note(baked_now) + way_text(*way);
  // (Both ends on the grid: there may be no way between them, or the search ran out of its budget.)
  return baked_note(baked_now) + "no way found from " + point_text(from) + " to " + point_text(to) +
         " (there is none, or the search gave up on a long one)\n" + nearest_text(navigation, "from", from) +
         nearest_text(navigation, "to", to);
}

std::string settings_text(const NavSettings& settings) {
  return "settings: cell_size " + meters(settings.cell_size) + ", agent_radius " + meters(settings.agent_radius) +
         ", agent_height " + meters(settings.agent_height) + ", max_step " + meters(settings.max_step) +
         ", max_slope " + number_text(settings.max_slope_degrees, kListDecimals) + " degrees, bake_on_load " +
         (settings.bake_on_load ? "true" : "false") + "\n";
}

std::string report_text(const NavBakeReport& report) {
  const std::string enlarged = report.cells_enlarged ? " (larger than asked: the level is big)" : "";
  return "grid: " + std::to_string(report.columns) + " columns of " + meters(report.cell_size) + enlarged + ", " +
         std::to_string(report.cells) + " walkable cells; baked in " +
         number_text(report.milliseconds, kMillisecondsDecimals) + " ms over " + std::to_string(report.frames) +
         (report.frames == 1 ? " frame\n" : " frames\n");
}

std::string navigation(Engine& engine) {
  bool baked_now = false;
  const Navigation& found = navigation_of(engine, baked_now);
  if (!found.baked()) return "not baked: the game cannot bake its navigation now\n" + settings_text(found.settings());
  return baked_note(baked_now) + report_text(found.report()) + settings_text(found.settings());
}

std::string clips_text(const AnimationPlayer& player) {
  const std::vector<std::string> names = player.names();
  if (names.empty()) return "clips: none (the scene has no animation)\n";
  std::string text = "clips (" + std::to_string(names.size()) + "):";
  for (std::size_t at = 0; at < std::min(names.size(), kMostClips); ++at)
    text += " " + names[at] + " " + seconds(player.duration(names[at]).value_or(0.0f)) + ";";
  if (names.size() > kMostClips) text += " and " + std::to_string(names.size() - kMostClips) + " more";
  return text + "\n";
}

// What the object plays now: its clip and where in it, its graph's state, its root motion.
std::string playing_text(Engine& engine, const SceneDesc& scene, const std::string& reference) {
  const ObjectId id = requested_object(engine, scene, reference);
  const AnimationPlayer& player = engine.animations();
  const Scene& running = engine.scene();
  if (!engine.scene().is_alive(id)) return object_label(engine, scene, id) + " destroyed\n";
  std::string text = object_label(engine, scene, id) + ": ";
  const std::optional<std::string> clip = player.clip_on(running, id);
  if (!clip) return text + "plays no clip\n";
  text += "plays " + *clip + " at " + seconds(player.time_on(running, id)) + " of " +
          seconds(player.duration(*clip).value_or(0.0f)) + (player.playing_on(running, id) ? "" : " (paused)");
  if (const auto state = player.graph_state(running, id)) text += ", graph state " + *state;
  if (player.root_motion(running, id)) text += ", root motion on";
  return text + "\n";
}

std::string animation(Engine& engine, const SceneDesc& scene, const mcp::Json& args) {
  std::string clips = clips_text(engine.animations());
  if (!args.contains("object")) return clips;
  return clips + playing_text(engine, scene, args["object"].get<std::string>());
}

// The bodies of the running scene by type, as `redgem` names them, and how many of them sleep.
struct BodyCount {
  std::array<int, static_cast<std::size_t>(BodyType::Vehicle) + 1> by_type{};
  int sleeping = 0;
};

BodyCount bodies_of(Engine& engine) {
  BodyCount count;
  const PhysicsWorld& physics = engine.physics();
  for (const ObjectId id : engine.scene().alive_ids()) {
    if (!physics.has_object(id)) continue;
    ++count.by_type[static_cast<std::size_t>(physics.body_type(id))];
    count.sleeping += physics.sleeping(id) ? 1 : 0;
  }
  return count;
}

std::string bodies_text(const BodyCount& count) {
  std::vector<std::string> kinds;
  for (std::size_t type = 1; type < count.by_type.size(); ++type) {
    if (count.by_type[type] == 0) continue;
    kinds.push_back(std::to_string(count.by_type[type]) + " " + body_type_name(static_cast<BodyType>(type)));
  }
  if (kinds.empty()) return "bodies: none\n";
  std::string text = "bodies:";
  for (const std::string& kind : kinds) text += " " + kind + ",";
  text.back() = ' ';
  return text + "(" + std::to_string(count.sleeping) + " sleeping)\n";
}

// The joints made for the scene's objects, its spawned copies' too: those still there, and
// those scripts removed (one that broke is neither: the world's count says it broke).
struct SceneJoints {
  int there = 0;
  int removed = 0;
};

SceneJoints scene_joints_of(Engine& engine) {
  SceneJoints count;
  const PhysicsWorld& physics = engine.physics();
  for (const auto& [object, joint] : engine.script_context().scene_joints) {
    if (physics.has_joint(joint.id)) {
      ++count.there;
    } else if (!physics.joint_broken(joint.id)) {
      ++count.removed;
    }
  }
  return count;
}

std::string joints_text(Engine& engine) {
  const JointCounts all = engine.physics().joint_counts();
  const SceneJoints scene = scene_joints_of(engine);
  return "joints: " + std::to_string(all.there) + " (" + std::to_string(all.broken) + " broken), " +
         std::to_string(scene.there) + " of them the scene's objects (" + std::to_string(scene.removed) +
         " removed by scripts)\n";
}

std::string physics(Engine& engine) { return bodies_text(bodies_of(engine)) + joints_text(engine); }

}  // namespace

std::string answer_motion_query(Engine& engine, const SceneDesc& scene, const mcp::Json& args) {
  const std::string action = args.at("action");
  if (action == kPathAction) return path(engine, args);
  if (action == kNavigationAction) return navigation(engine);
  if (action == kAnimationAction) return animation(engine, scene, args);
  if (action == kPhysicsAction) return physics(engine);
  throw std::invalid_argument("action must be inspect, raycast, overlap, path, navigation, animation or physics");
}

}  // namespace redgem::tools
