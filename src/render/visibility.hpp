#pragma once

// What a view of the scene is worth drawing: where every object is, the sphere around each mesh,
// and whether that sphere is in view, big enough and at its distance. No window and no graphics
// card needed, so it can be tested.

#include <raylib.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/math.hpp"
#include "render/culling.hpp"
#include "render/level_span.hpp"
#include "render/shadow_reach.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/transform.hpp"

namespace redgem::render_math {

// Parts that look smaller than this (radius over distance from the camera, radians) are skipped:
// a car's bolts at 50 m. Shadows of small things disappear sooner.
inline constexpr float kMinVisibleAngle = 0.0025f;
inline constexpr float kMinShadowAngle = 0.008f;
inline constexpr float kSkinnedBoundsMargin = 1.5f;  // animated limbs reach beyond the bind pose

// Where every object is in the world, by object id (destroyed objects keep what they had).
// Parents are created before their children, so a parent's place is reused instead of walking
// each object's chain of parents again.
void world_transforms(const Scene& scene, std::vector<Transform>& worlds);
// Whether each object is shown, by object id (see Scene::shown): worked out the same way, a
// parent's answer reused for its children.
void shown_objects(const Scene& scene, std::vector<std::uint8_t>& shown);

struct BoundingSphere {
  Vec3 center;
  float radius = 0.0f;
};
// The sphere around a mesh placed in the world.
BoundingSphere world_sphere(const Bounds& bounds, const Transform& world);
// A skinned mesh is placed by its skeleton, not by its own node: the sphere follows the first
// bone, with room for limbs that swing out of the bind pose's bounds.
BoundingSphere skinned_sphere(const Bounds& bounds, const Matrix& first_bone);
// The smallest angle (radians) a part may look to still be drawn: `asked` when positive, or the
// usual one of the pass.
float smallest_angle_drawn(float asked, bool depth_pass);

// Half of a box's diagonal: the radius of the sphere around it.
float half_diagonal(const Bounds& bounds);
// False for objects that are never drawn: destroyed, not `shown` (it or an object above it is
// hidden), without a (known) mesh, or prefabs outside the editor.
bool has_something_to_draw(const GameObject& object, bool shown, bool show_prefabs, std::size_t mesh_count);

// A nearer cascade of the sun's shadows, as a farther cascade's pass sees it (see
// shadowed_nearer). Its sun view takes the world to -1..1 across its tile.
struct NearerCascade {
  Matrix view_projection{};
  float inner = 0.0f;            // how far from the tile's middle, in those units, a caster's shadow may reach
  float per_meter = 0.0f;        // those units a meter, across
  float depth_per_meter = 0.0f;  // and along the sun's view (its depth, -1..1 from its near plane to its far one)
};
inline constexpr int kMaxNearerCascades = 3;  // the cascades before the last (kMaxShadowCascades - 1)
using NearerCascades = std::array<NearerCascade, kMaxNearerCascades>;

// Which casters a pass of a kept shadow cascade draws (see shadow_cascades.hpp): all of them, those
// it holds (what stands still), or those drawn over it every frame (what moves).
enum class Casters { All, Held, Moving };

// Which share of its casters a pass draws: part `part` of `parts` (a cascade drawn a part a frame).
struct CasterShare {
  int part = 0;
  int parts = 1;
};

// One view of the scene: what it can see and who judges how big things look. A cascade of the
// sun's shadows also knows the cascades before it (`nearer`, the first `nearer_count`) and which
// of its casters it draws.
struct View {
  Frustum frustum;
  Vec3 viewer;
  float min_angle = 0.0f;
  NearerCascades nearer{};
  int nearer_count = 0;
  Casters casters = Casters::All;
  CasterShare share{};
  // The smallest a scattered copy is drawn, as an angle, when it is more than `min_angle`: a view
  // that is drawn small and blurred (a reflection) leaves out the grass it could not show.
  float copy_min_angle = 0.0f;
  float level_scale = kNoLevelBias;  // how much farther than they are levels of detail judge copies (level_span.hpp)
  bool blades = true;                // whether it draws blade fields (Grass.field): a reflection does not
  float sway = 0.0f;                 // meters the wind may carry a copy past its bounds
  ShadowReach reach{};               // a cascade looked up only for what the camera sees: where its casters are
};
// The smallest angle a scattered copy is drawn at in `view`.
inline float copy_angle(const View& view) { return std::max(view.min_angle, view.copy_min_angle); }
// Whether a view draws a caster that is `moving` (see still_casters.hpp) or stands still.
bool draws_caster(const View& view, bool moving);
// Whether a view draws a set of copies, `blades` when they are a blade field's.
bool draws_blades(const View& view, bool blades);
// Whether a caster known by `key` (an object's slot, a cell's number) is in the view's share.
bool in_share(const View& view, std::size_t key);
// True when the sphere is in the view, looks big enough, is within [from, to) meters and, for a
// cascade of the sun's shadows, may cast into what the camera sees.
bool worth_drawing(const View& view, const BoundingSphere& sphere, float from, float to);
// Whether every shadow a caster in `sphere` casts falls well inside a nearer cascade, which holds the
// caster: the lit shader looks every point there up in that cascade (or a nearer one), never in
// this one. (In the sun's view a shadow falls straight below its caster, along the view.)
bool shadowed_nearer(const View& view, const BoundingSphere& sphere);

// What a pass judges one object by, worked out once a frame: the sphere around its mesh where it
// is now. A mesh without bounds is judged by distance alone, from where its object is (the
// sphere's center then).
struct Sight {
  BoundingSphere sphere;
  bool bounded = false;
};
Sight sight_of(const Bounds& bounds, const Transform& world);
// The same for a skinned mesh, placed by its skeleton's first bone.
Sight skinned_sight_of(const Bounds& bounds, const Transform& world, const Matrix& first_bone);
// Whether a view draws what has that sight and is drawn within [from, to) meters.
bool sighted(const View& view, const Sight& sight, float from, float to);

}  // namespace redgem::render_math
