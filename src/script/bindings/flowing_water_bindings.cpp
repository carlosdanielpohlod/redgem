// Flowing water natives: River.new's and Waterfall.new's water (ruby/engine/river.rb and
// waterfall.rb hold the defaults, the sounds and the mist). Each adds a material and a mesh to the
// running scene's description (the renderer puts them on the card next frame) and an object
// showing it.

#include <mruby.h>
#include <mruby/array.h>

#include <memory>
#include <string>
#include <vector>

#include "scene/color_space.hpp"
#include "scene/fall_mist.hpp"
#include "scene/flowing_water.hpp"
#include "scene/particle_emitters.hpp"
#include "scene/river_field.hpp"
#include "scene/river_solids.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr mrb_int kLookNumbers = 8;  // color (r, g, b: 0 to 255), absorption (r, g, b), ripple, ripple length
constexpr mrb_int kRed = 0;          // channels, in a color and in an absorption
constexpr mrb_int kGreen = 1;
constexpr mrb_int kBlue = 2;
constexpr mrb_int kAbsorptionAt = 3;
constexpr mrb_int kRippleAt = 6;
constexpr mrb_int kRippleLengthAt = 7;
constexpr mrb_float kMostAbsorption = 20.0;  // per meter: murkier is mud
constexpr mrb_float kMostRipple = 0.5;       // meters
constexpr mrb_float kShortestRipple = 0.05;  // meters
constexpr mrb_float kLongestRipple = 10.0;
constexpr mrb_float kNoFoam = 0.0;
constexpr mrb_float kAllFoam = 1.0;
constexpr int kRiverArgs = 6;
constexpr int kFallArgs = 11;
constexpr int kMistArgs = 3;
constexpr mrb_int kDensityAt = 0;  // in a waterfall's [density, aeration, wet]
constexpr mrb_int kAerationAt = 1;
constexpr mrb_int kWetAt = 2;
constexpr mrb_int kBodyNumbers = 3;
constexpr mrb_int kSpacingAt = 0;  // in a waterfall's [rope spacing, rope length, rope irregularity]
constexpr mrb_int kLengthAt = 1;
constexpr mrb_int kIrregularityAt = 2;
constexpr mrb_int kRopeNumbers = 3;
constexpr mrb_float kWholeSheet = 1.0;  // the most density: whole down to its foot
constexpr mrb_int kStepNumbers = 3;     // a profile's step: [down, out, width]
constexpr mrb_int kDownAt = 0;
constexpr mrb_int kOutAt = 1;
constexpr mrb_int kStepWidthAt = 2;
constexpr std::size_t kApproachPoints = 2;  // the start of a sheet before its lip (flowing_water.hpp)
constexpr std::size_t kMostSteps = kMostFlowPoints - kLeastFlowPoints - kApproachPoints;  // with its lip, its foot

// (Every water adds its mesh and material to it: none in the editor's scenery.)
SceneDesc& scene_desc(mrb_state* mrb) {
  refuse_in_scenery(mrb, "River.new and Waterfall.new");
  return required(mrb, context(mrb).scene_desc, "River.new and Waterfall.new need a running game");
}

bool is_list(mrb_value value) { return mrb_array_p(value); }

bool point_count_fits(mrb_value list) {
  const auto count = static_cast<std::size_t>(RARRAY_LEN(list));
  return count >= kLeastFlowPoints && count <= kMostFlowPoints;
}

// A list of 2 to 256 points (Vector3 or [x, y, z]).
std::vector<Vec3> points_arg(mrb_state* mrb, mrb_value list) {
  if (!is_list(list) || !point_count_fits(list))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "points: is a list of %d to %d points", static_cast<int>(kLeastFlowPoints),
               static_cast<int>(kMostFlowPoints));
  std::vector<Vec3> points;
  for (mrb_int i = 0; i < RARRAY_LEN(list); ++i) points.push_back(to_vec3(mrb, mrb_ary_ref(mrb, list, i)));
  return points;
}

float width_arg(mrb_state* mrb, mrb_value width) {
  const mrb_float meters = from_to(mrb, mrb_as_float(mrb, width), 0.0, kMostFlowWidth, "width:");
  return static_cast<float>(more_than(mrb, meters, 0.0, "width:"));
}

// A river's points with their widths: one width for all, or one for each point.
std::vector<FlowPoint> path_arg(mrb_state* mrb, mrb_value list, mrb_value widths) {
  const std::vector<Vec3> points = points_arg(mrb, list);
  const bool each = is_list(widths);
  if (each && RARRAY_LEN(widths) != static_cast<mrb_int>(points.size()))
    mrb_raise(mrb, E_ARGUMENT_ERROR, "width: is a number, or a list of one for each point");
  std::vector<FlowPoint> path;
  path.reserve(points.size());
  for (std::size_t i = 0; i < points.size(); ++i)
    path.push_back({points[i], width_arg(mrb, each ? mrb_ary_ref(mrb, widths, static_cast<mrb_int>(i)) : widths)});
  return path;
}

mrb_float look_number(mrb_state* mrb, mrb_value look, mrb_int at) {
  return mrb_as_float(mrb, mrb_ary_ref(mrb, look, at));
}

// The water's color (as a picker shows it: 0 to 255) in linear light.
Color color_at(mrb_state* mrb, mrb_value look) {
  const auto channel = [&](mrb_int at) {
    return linear_from_srgb(channel_from(mrb, look_number(mrb, look, at), "a water color channel"));
  };
  return {channel(kRed), channel(kGreen), channel(kBlue), 1.0f};
}

Vec3 absorption_at(mrb_state* mrb, mrb_value look) {
  const auto channel = [&](mrb_int at) {
    return static_cast<float>(
        from_to(mrb, look_number(mrb, look, kAbsorptionAt + at), 0.0, kMostAbsorption, "absorption:"));
  };
  return {channel(kRed), channel(kGreen), channel(kBlue)};
}

// The look ruby/engine/river.rb hands on: [r, g, b, absorption r, g, b, ripple, ripple_length].
FlowLook look_arg(mrb_state* mrb, mrb_value look) {
  if (!is_list(look) || RARRAY_LEN(look) != kLookNumbers)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a water look has 8 numbers");
  FlowLook flow;
  flow.color = color_at(mrb, look);
  flow.absorption = absorption_at(mrb, look);
  flow.ripple = static_cast<float>(from_to(mrb, look_number(mrb, look, kRippleAt), 0.0, kMostRipple, "ripple:"));
  flow.ripple_length = static_cast<float>(
      from_to(mrb, look_number(mrb, look, kRippleLengthAt), kShortestRipple, kLongestRipple, "ripple_length:"));
  return flow;
}

float speed_arg(mrb_state* mrb, mrb_float speed) {
  return static_cast<float>(from_to(mrb, speed, 0.0, kMostFlowSpeed, "speed:"));
}

int add_material(mrb_state* mrb, MaterialDesc material) {
  SceneDesc& desc = scene_desc(mrb);
  desc.materials.push_back(std::move(material));
  return static_cast<int>(desc.materials.size() - 1);
}

// The mesh in the running scene, and an object showing it at `origin` (its vertices are from there).
mrb_value show_mesh(mrb_state* mrb, MeshDesc mesh, Vec3 origin) {
  const auto& make = context(mrb).make_object;
  if (!make) mrb_raise(mrb, E_RUNTIME_ERROR, "River.new and Waterfall.new need a running game");
  SceneDesc& desc = scene_desc(mrb);
  NodeDesc node;
  node.name = mesh.name;
  node.mesh = static_cast<int>(desc.meshes.size());
  desc.meshes.push_back(std::move(mesh));
  SpawnRequest request;
  request.world = Transform{origin, {}, Vec3::one()};
  return object_or_nil(mrb, paused(mrb, [&] { return make(node, request); }));
}

// How the river's water runs, foams and churns, round the rock and banks the running scene's meshes
// stand in it. (On the engine's clock, not the script's: a long, wide river takes a while.)
std::shared_ptr<const FlowField> field_of(mrb_state* mrb, const RiverShape& river) {
  return paused(mrb, [&] {
    const RiverSolids solids(scene(mrb), scene_desc(mrb), river);
    return std::make_shared<const FlowField>(river_field(river, [&solids](Vec3 point) { return solids.solid(point); }));
  });
}

// River.__make(name, points, width (a number or one for each point), speed, foam, look) -> its object
mrb_value river_make(mrb_state* mrb, mrb_value) {
  mrb_value points, widths, look;
  mrb_float speed = 0.0, foam = 0.0;
  const char* name = nullptr;
  mrb_get_args(mrb, "zooffo", &name, &points, &widths, &speed, &foam, &look);
  const RiverShape river{path_arg(mrb, points, widths), speed_arg(mrb, speed),
                         static_cast<float>(from_to(mrb, foam, kNoFoam, kAllFoam, "foam:"))};
  const FlowLook flow = look_arg(mrb, look);
  if (sample_flow_path(river.path, 1.0f).empty())
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a river's points are all in one place");
  MaterialDesc material = flowing_material(name, WaterFlow::River, flow);
  material.water.field = field_of(mrb, river);
  const int made = add_material(mrb, std::move(material));
  const Vec3 origin = river.path.front().point;
  return show_mesh(mrb, river_mesh(name, river, made, origin), origin);
}

bool falls(const std::vector<Vec3>& points) { return points.back().y < points.front().y; }

// What Waterfall.__make is given, read and checked.
FallShape fall_arg(mrb_state* mrb, mrb_value points, mrb_float width, mrb_float speed, mrb_float pool) {
  FallShape fall;
  fall.points = points_arg(mrb, points);
  if (!falls(fall.points)) mrb_raise(mrb, E_ARGUMENT_ERROR, "a waterfall's last point is below its first");
  if (!falls_away(fall.points))
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a waterfall's points must lead away from its lip, not straight down");
  fall.width = width_arg(mrb, mrb_float_value(mrb, width));
  fall.speed = speed_arg(mrb, speed);
  fall.pool = static_cast<float>(from_to(mrb, pool, 0.0, kMostPoolRadius, "pool:"));
  return fall;
}

// A step of a profile, [down, out, width], checked: under the lip and over the foot `drop` meters
// down, and no higher than the step before it.
bool is_step(mrb_value step) { return is_list(step) && RARRAY_LEN(step) == kStepNumbers; }

FallStep step_arg(mrb_state* mrb, mrb_value step, float drop, float above) {
  if (!is_step(step)) mrb_raise(mrb, E_ARGUMENT_ERROR, "a profile's step is [down, out] or [down, out, width]");
  FallStep fall;
  fall.down = static_cast<float>(from_to(mrb, look_number(mrb, step, kDownAt), 0.0, drop, "a profile's down"));
  if (fall.down < above) mrb_raise(mrb, E_ARGUMENT_ERROR, "a profile's steps go down from the lip, never up");
  fall.out = static_cast<float>(
      from_to(mrb, look_number(mrb, step, kOutAt), -kMostFlowWidth, kMostFlowWidth, "a profile's out"));
  fall.width =
      static_cast<float>(from_to(mrb, look_number(mrb, step, kStepWidthAt), 0.0, kMostFlowWidth, "a profile's width"));
  return fall;
}

bool step_count_fits(mrb_value steps) {
  return is_list(steps) && static_cast<std::size_t>(RARRAY_LEN(steps)) <= kMostSteps;
}

// Whether a fall has a profile but more points than its lip and its foot.
bool profile_with_more_points(mrb_value steps, const FallShape& fall) {
  return RARRAY_LEN(steps) > 0 && fall.points.size() != kLeastFlowPoints;
}

// A waterfall's profile ([[down, out, width], ...], each step no higher than the one before) into
// `fall`, checked: only for a fall given its lip and its foot.
void profile_arg(mrb_state* mrb, mrb_value steps, FallShape& fall) {
  if (!step_count_fits(steps))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "profile: is a list of at most %d steps", static_cast<int>(kMostSteps));
  if (profile_with_more_points(steps, fall))
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a waterfall with a profile: has only its lip and its foot as points:");
  const float drop = fall.points.front().y - fall.points.back().y;
  float above = 0.0f;
  for (mrb_int i = 0; i < RARRAY_LEN(steps); ++i) {
    fall.profile.push_back(step_arg(mrb, mrb_ary_ref(mrb, steps, i), drop, above));
    above = fall.profile.back().down;
  }
}

// How far round a pool its stops are looked for, for each meter of its radius (past its lobes).
constexpr float kPoolSearch = 1.5f;

// A hit nearer than this began inside what it hit (the pool's middle is in it): it does not count.
constexpr float kInsideHit = 0.01f;
// A surface whose normal points up more than this is ground under the pool, not something in it.
constexpr float kGroundUp = 0.7f;

// Whether a ray out from a pool's middle met rock or a bank standing in it.
bool stands_in_pool(const RaycastHit& hit) { return hit.distance > kInsideHit && hit.normal.y < kGroundUp; }

// How far out from a fall's pool rock or a bank stands way `way`; kNoPoolStop if nothing does. Only
// what stays put counts: what moves (a player, a crate) would leave a hole after it went.
float pool_stop(const PhysicsWorld& physics, const FallShape& fall, int way) {
  const float search = fall.pool * kPoolSearch;
  for (const RaycastHit& hit : physics.static_surfaces(pool_middle(fall), pool_direction(way), search))
    if (stands_in_pool(hit)) return hit.distance;
  return kNoPoolStop;
}

// How far out from a fall's pool something solid stands each way (FallShape::pool_stops), from the
// running game's physics; none without it.
std::vector<float> pool_stops(mrb_state* mrb, const FallShape& fall) {
  const PhysicsWorld* physics = context(mrb).physics;
  if (physics == nullptr || fall.pool <= 0.0f) return {};
  std::vector<float> stops;
  for (int way = 0; way <= kPoolDirections; ++way) stops.push_back(pool_stop(*physics, fall, way));
  return stops;
}

// The looks of a waterfall's falling water (its sheet and pool) and of its basin's calm water.
struct FallLooks {
  FlowLook fall;
  FlowLook basin;
};

// The waterfall's mesh, its materials added: the sheet, the pool, and the basin (when it has one)
// at its foot.
MeshDesc fall_with_basin(mrb_state* mrb, const std::string& name, const FallShape& fall, float basin,
                         const FallLooks& looks) {
  const FlowLook& flow = looks.fall;
  const int sheet = add_material(mrb, sheet_material(name + " sheet", fall, flow));
  const int foam = add_material(mrb, flowing_material(name + " pool", WaterFlow::Pool, flow));
  const Vec3 origin = fall.points.front();
  MeshDesc mesh = fall_mesh(name, fall, sheet, foam, origin);
  if (basin <= 0.0f) return mesh;
  const int water = add_material(mrb, flowing_material(name + " basin", WaterFlow::Basin, looks.basin));
  add_basin(mesh, basin, water, fall.points.back() - origin);
  return mesh;
}

// A sheet's density, aeration and how far its spray wets ([density, aeration, wet]) into `fall`, checked.
void body_arg(mrb_state* mrb, mrb_value body, FallShape& fall) {
  if (!is_list(body) || RARRAY_LEN(body) != kBodyNumbers)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a waterfall's body is [density, aeration, wet]");
  fall.density = static_cast<float>(from_to(mrb, look_number(mrb, body, kDensityAt), 0.0, kWholeSheet, "density:"));
  fall.aeration =
      static_cast<float>(from_to(mrb, look_number(mrb, body, kAerationAt), 0.0, kMostAeration, "aeration:"));
  fall.wet = static_cast<float>(from_to(mrb, look_number(mrb, body, kWetAt), 0.0, kMostWet, "wet:"));
}

// A sheet's ropes ([spacing, length, irregularity]) into `fall`, checked.
void ropes_arg(mrb_state* mrb, mrb_value ropes, FallShape& fall) {
  if (!is_list(ropes) || RARRAY_LEN(ropes) != kRopeNumbers)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a waterfall's ropes are [spacing, length, irregularity]");
  const auto number = [&](mrb_int at, mrb_float least, mrb_float most, const char* what) {
    return static_cast<float>(from_to(mrb, look_number(mrb, ropes, at), least, most, what));
  };
  fall.ropes.spacing = number(kSpacingAt, kLeastRopeSpacing, kMostRopeSpacing, "rope_spacing:");
  fall.ropes.length = number(kLengthAt, kLeastRopeLength, kMostRopeLength, "rope_length:");
  fall.ropes.irregularity = number(kIrregularityAt, 0.0, kMostRopeIrregularity, "rope_irregularity:");
}

// Waterfall.__make(name, points, width, speed, pool, basin, [density, aeration, wet], [rope spacing,
// rope length, rope irregularity], profile, look, basin_look) -> its object
mrb_value fall_make(mrb_state* mrb, mrb_value) {
  mrb_value points, body, ropes, profile, look, basin_look;
  mrb_float width = 0.0, speed = 0.0, pool = 0.0, basin = 0.0;
  const char* name = nullptr;
  mrb_get_args(mrb, "zoffffooooo", &name, &points, &width, &speed, &pool, &basin, &body, &ropes, &profile, &look,
               &basin_look);
  FallShape fall = fall_arg(mrb, points, width, speed, pool);
  body_arg(mrb, body, fall);
  ropes_arg(mrb, ropes, fall);
  profile_arg(mrb, profile, fall);
  fall.pool_stops = pool_stops(mrb, fall);
  const auto radius = static_cast<float>(from_to(mrb, basin, 0.0, kMostPoolRadius, "basin:"));
  const MeshDesc mesh = fall_with_basin(mrb, name, fall, radius, {look_arg(mrb, look), look_arg(mrb, basin_look)});
  return show_mesh(mrb, mesh, fall.points.front());
}

// Waterfall.__mist(object, offset, opacity) -> the id of an emitter of the mist (scene/fall_mist.hpp)
// at `offset` from the object, its puffs `opacity` (0 to 1) as opaque as usual; 0 (none) where
// particles are not drawn.
mrb_value fall_mist_emitter(mrb_state* mrb, mrb_value) {
  mrb_value object, offset;
  mrb_float opacity{};
  mrb_get_args(mrb, "oof", &object, &offset, &opacity);
  alive_id(mrb, object);
  const auto share = static_cast<float>(from_to(mrb, opacity, 0.0, kFullMist, "mist_opacity:"));
  if (!context(mrb).renders_particles) return mrb_int_value(mrb, kNoEmitter);
  auto& emitters = required(mrb, context(mrb).particle_emitters, "Waterfall mist needs a running game");
  FallMist mist = fall_mist(share);
  mist.burst.position = to_vec3(mrb, offset);
  const int id = emitters.create(scene(mrb), wrapped_handle(mrb, object), mist.burst, mist.rate);
  if (id == kNoEmitter) mrb_raise(mrb, E_RUNTIME_ERROR, "no room for another particle emitter");
  return mrb_int_value(mrb, id);
}

}  // namespace

void install_flowing_water_bindings(mrb_state* mrb) {
  RClass* river = mrb_define_class(mrb, "River", mrb->object_class);
  mrb_define_class_method(mrb, river, "__make", river_make, MRB_ARGS_REQ(kRiverArgs));
  RClass* fall = mrb_define_class(mrb, "Waterfall", mrb->object_class);
  mrb_define_class_method(mrb, fall, "__make", fall_make, MRB_ARGS_REQ(kFallArgs));
  mrb_define_class_method(mrb, fall, "__mist", fall_mist_emitter, MRB_ARGS_REQ(kMistArgs));
}

}  // namespace redgem
