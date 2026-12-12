#pragma once

// Copies of a mesh placed in great numbers that are not objects of their own: a meadow's grass, a
// forest's trees, the rubble of a city (Scatter in Ruby). They are only drawn: nothing simulates,
// collides with or scripts them, so a scene can have tens of thousands. Where they go is worked
// out here, and is the same for the same seed on every machine.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

#include "core/math.hpp"
#include "scene/impostor.hpp"
#include "scene/scatter_spacing.hpp"
#include "scene/scene_desc.hpp"
#include "scene/transform.hpp"

namespace redgem {

class Scene;
struct GameObject;

// The most copies a scene's sets may hold together. Each copy is one drawing record (9 texels of
// the frame's texture, at most 2048 by 2048 on every graphics card), whatever its levels of
// detail: every level draws the same records.
inline constexpr std::size_t kMaxScatteredCopies = 262144;

// A level of detail made for one of a set's meshes when it loaded (scene/auto_lods.hpp): its
// mesh, drawn once a copy's bounding sphere (`radius` in the mesh's own space, times the copy's
// scale) covers less than `below` of the view's height. One the editor made and saved holds its
// switch; one made as the game loaded (`made`) moves it with the quality's level detail.
struct ScatterDetail {
  int mesh = kNoIndex;
  float below = 0.0f;
  float radius = 0.0f;
  bool made = false;
};

// A lighter mesh taking over from this distance, in meters. It shares the base template's
// transform and tint; models must use the same origin, size and orientation.
struct ScatterLod {
  int mesh = kNoIndex;
  float from = 0.0f;
  std::vector<ScatterDetail> details{};  // its own levels of detail, nearest first
};

// A representation's drawing range, including overlap for dithered transitions.
struct ScatterLevel {
  int mesh = kNoIndex;
  float from = 0.0f;
  float to = std::numeric_limits<float>::infinity();
};

// Copies of one mesh, as its object looked when they were placed.
struct ScatterSet {
  int id = 0;
  std::vector<ScatterLod> lods;  // ordered by distance, after the base mesh
  int mesh = kNoIndex;
  std::vector<ScatterDetail> details{};  // the base mesh's levels of detail, nearest first
  Vec3 tint = Vec3::one();
  float glow = 1.0f;  // times its materials' glow (see GameObject)
  // Drawn only while this far from the camera, in meters (see GameObject).
  float visible_from = 0.0f;
  float visible_to = std::numeric_limits<float>::infinity();
  bool cast_shadow = true;
  bool sways = true;  // whether wind sways its foliage (see GameObject)
  std::vector<Transform> places;
  bool mirrored = false;    // its places mirror every copy (a template under a mirror): drawn the right way out
  std::vector<Vec3> tints;  // one per place, multiplying `tint`; empty: all alike
  // Meters over which copies fade out before `visible_to` (and in after a `visible_from` above
  // zero) instead of popping; 0: they do not fade.
  float fade = 0.0f;
  float normals_up = 0.0f;  // 0..1: how far the copies' normals are bent toward their own up (grass lit as a meadow)
  // The ground layer the copies grow on, which takes their color where they end (Scatter.place's
  // cover_from:): its terrain's node and the layer's number. kNoIndex for none.
  int cover_node = kNoIndex;
  int cover_layer = kNoIndex;
  // Past its `from`, the copies are drawn as impostors of the base mesh (Scatter.place's
  // impostor_from:), cross-fading over `fade` with the level before.
  ImpostorDesc impostor{};
};

// The levels of detail made for a template's mesh (its children drawn by their size on screen,
// see scene/auto_lods.hpp), nearest first: what its copies are drawn with between its own levels.
std::vector<ScatterDetail> scatter_details(const Scene& scene, const GameObject& object);

// Where a level of detail that starts `from` meters out is fully drawn: it fades in over `fade`
// meters from there, unless it starts at the camera. A lighter level may take over only past that,
// or the level before would fade in and out at once: the dither keeps complementary pixels of two
// levels, so three cross-fading at one distance would leave holes.
inline float fully_drawn_from(float from, float fade) { return from > 0.0f ? from + fade : from; }

// Drawing ranges for the base mesh and its lighter replacements. Adjacent levels overlap
// for `fade` meters, keeping complementary pixels through the existing dither.
std::vector<ScatterLevel> scatter_levels(const ScatterSet& set);

// What copies are asked for: `count` of them over a box (`low` its corner with the smallest x, y
// and z, `high` the opposite one), each turned at random around the vertical and scaled between
// `smallest` and `largest`.
struct ScatterRequest {
  std::size_t count = 0;
  Vec3 low;
  Vec3 high;
  std::uint32_t seed = 0;
  float smallest = 1.0f;
  float largest = 1.0f;
  bool align = false;  // stands along the ground's slope instead of upright
  // Meters on the ground's plane no two copies stand closer than, nor any of them to a copy at
  // `apart_from` (other sets'). 0: anywhere.
  float spacing = 0.0f;
  std::vector<Vec3> apart_from;
  ScatterClumps clumps{};  // patches the copies gather in; none unless asked
};

// Where a ray straight down from `above` meets what copies stand on, within `depth` meters.
struct GroundHit {
  Vec3 point;
  Vec3 normal = Vec3::up();
};
using GroundProbe = std::function<std::optional<GroundHit>(Vec3 above, float depth)>;

// Where the copies go. With a ground, each stands where a ray from the top of the box down meets
// it, and is not placed where it does not; without one (an empty probe), on the bottom of the box.
// Every try takes its random numbers whether or not it is placed: the others stay where they were.
// A try too near a copy already placed (or one of `apart_from`), or that a clump's chance leaves
// out, places nothing, so `count` is how many tries there are and a crowded box places fewer.
std::vector<Transform> scatter_places(const ScatterRequest& request, const GroundProbe& ground);

// Copies over the box one to each cell of a grid about `spacing` meters a side (the cells divide
// the box evenly), somewhere in it at random, turned and scaled as scatter_places turns and
// scales them (`request.count` is not used): ground covered evenly, without the clusters and
// gaps of copies placed anywhere.
std::vector<Transform> grid_places(const ScatterRequest& request, float spacing, const GroundProbe& ground);
// How many cells that grid has: the most copies it may place.
std::size_t grid_cells(const ScatterRequest& request, float spacing);

// Every place scaled by the template's own scale, on top of its own.
void scale_places(std::vector<Transform>& places, Vec3 scale);

// Every set of copies of a scene.
class Scattered {
 public:
  // Adds a set and returns its id, by which it is removed: never the same for two sets of a
  // session, whatever their scenes. Nothing (0) when there would be more than kMaxScatteredCopies
  // copies.
  int add(ScatterSet set);
  bool remove(int id);
  void clear();
  std::size_t copies() const;
  const std::vector<ScatterSet>& sets() const { return sets_; }
  // Changes whenever the sets do, and is never the same for two scenes of a session (so whoever
  // drew another scene's copies knows to start over).
  std::uint64_t version() const { return version_; }

 private:
  void changed();
  static int next_id();

  std::vector<ScatterSet> sets_;
  std::uint64_t version_ = 0;
};

}  // namespace redgem
