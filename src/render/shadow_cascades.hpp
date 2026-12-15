#pragma once

// Cascaded sun shadows (Environment::shadow_cascades): the stretch of the view the sun's shadows
// reach is cut into slices along the camera's view, nearer ones thinner, and each slice gets a
// tile of the shadow map. A tile covers the sphere around the camera that holds its slice however
// the camera turns, and moves in whole texels only: turning in place changes no shadow, and
// moving leaves shadow edges still. One cascade is the single map of capture_views.hpp. No window
// and no graphics card needed, so it can be tested.

#include <raylib.h>

#include <array>
#include <cstdint>
#include <vector>

#include "core/math.hpp"
#include "render/capture_views.hpp"
#include "render/visibility.hpp"

namespace redgem::render_math {

inline constexpr int kMaxShadowCascades = 4;  // MAX_CASCADES in the lit shader
// How the slices are cut: 0 evenly, 1 each a constant factor deeper than the last.
inline constexpr float kCascadeSplitBlend = 0.75f;
// Meters above the sphere a cascade covers where what casts a shadow into it still counts.
inline constexpr float kCastersAbove = 100.0f;

// How far each slice reaches, meters from the camera: the last at `distance`.
using CascadeEnds = std::array<float, kMaxShadowCascades>;
CascadeEnds cascade_ends(int count, float near, float distance);

// The camera, as the cascades see it.
struct CascadeCamera {
  Vector3 position;
  float tan_half_fov = 0.0f;  // vertical
  float aspect = 1.0f;        // width over height
  float near = 0.0f;          // meters
};

// Meters from the camera to the farthest corner of the slice of the view ending `to` meters along
// it: the radius of the sphere around the camera that holds the slice whichever way it looks.
float slice_reach(const CascadeCamera& camera, float to);

// One cascade: the sun's view of it, the meters it covers across, and its tile of the map (corner
// and size, in the map's texture coordinates).
struct Cascade {
  SunView view;
  float extent = 0.0f;
  Vector2 corner{};
  float size = 1.0f;
};
struct Cascades {
  std::array<Cascade, kMaxShadowCascades> cascades{};
  int count = 0;
  // Meters back each cascade's sun view sits: at least kCastersAbove beyond the largest cascade's
  // sphere. The sun's view holds depth up to twice that.
  float sun_distance = kShadowSunDistance;
};
// What the lit shader does with the cascades (lit_shadows.hpp), which says where a cascade is ever
// looked up: a point is looked up in the first cascade it lies kShadowFade inside (a share of the
// tile from its border), and blended into the next one over the kCascadeBlend before that, so no
// seam shows where one cascade gives way to the next. The nearest kSoftShadowCascades are filtered
// as wide as the sun is.
inline constexpr float kShadowFade = 0.08f;         // SHADOW_FADE
inline constexpr float kCascadeBlend = 0.06f;       // CASCADE_BLEND
inline constexpr int kSoftShadowCascades = 2;       // SOFT_CASCADES
inline constexpr float kShadowFilterTexels = 2.0f;  // SHADOW_KERNEL: the filter reads this far around
inline constexpr float kShadowNormalOffset =
    0.06f;  // SHADOW_NORMAL_OFFSET: meters the lookup moves, a base texel's worth
inline constexpr float kSpareShadowTexels = 1.0f;  // one more, for rounding
// Meters a copy sways past where it stands, a unit of wind: the vertex shader's WIND_REACH, times
// its gusts' 1.4 across and its lift, rounded up.
inline constexpr float kSwayPerWind = 0.25f;

// One cascade covers the map's single square (as without cascades); more share it, a quarter each,
// with the sun far enough back to hold the farthest slice (see Cascades::sun_distance).
Cascades fit_cascades(const CascadeCamera& camera, Vec3 to_sun, int count, float distance);

// The texels of one cascade's tile along a side.
int cascade_texels(int count);
// How much larger a texel of a cascade is than one of the single map.
float cascade_scale(const Cascade& cascade, int count);
// How many times coarser cascade `index`'s texels are than the nearest one's (1 for the nearest):
// its casters' levels of detail are judged that many times as far, as a texel of it holds that much
// more of each (a whole scan's leaves and a lighter level's cast the same shadow there).
float cascade_level_scale(const Cascades& used, int index);

// Whether a cascade's casters may be left out where their shadows fall only where nearer cascades
// are looked up: one filtered by the sun's size reads too far around to tell.
bool leaves_out_nearer(int cascade);
static_assert(kMaxNearerCascades == kMaxShadowCascades - 1, "every cascade but the last may be a nearer one");

// The sun's view holds depth from this near plane to twice its distance back (Cascades::sun_distance).
inline constexpr double kShadowNearPlane = 1.0;  // meters
double shadow_far_plane(const Cascades& cascades);

// How cascade `farther`'s pass sees cascade `nearer` (`view_projection`: the sun's view of it,
// world to -1..1), with copies swaying in `wind`: where a caster may be left out of `farther` because
// every shadow it casts falls where `nearer` is looked up, as far in as `farther`'s lookups read
// around a point.
NearerCascade nearer_cascade(const Cascades& cascades, int nearer, const Matrix& view_projection, int farther,
                             float wind);

// The cascades that leave out nearer ones' casters (the far ones) are kept as drawn for as long as
// what they show is where it was: the lit shader reads them through the matrix they were drawn with.
// Their casters were left out against where the nearer cascades were then, so those may have moved
// since by kKeptCascadeDrift at most: nearer_cascade keeps that much more border. What stands still
// is held in them (still_casters.hpp); what moves is drawn over a copy of that every frame.
//
// Once one has drifted kRebuildDrift, its next one is drawn aside a part a frame (a share of the
// casters each, as the cascades stood when it began) while the kept one is still shown, and takes
// its place when whole: a moving view spreads the cascade's cost over frames instead of drawing it
// whole every few.
inline constexpr float kKeptCascadeDrift = 1.5f;  // meters
inline constexpr float kRebuildDrift = 0.25f;     // meters
inline constexpr int kBuildParts = 4;
inline constexpr float kSameSunCosine = 0.99999f;  // a sun turned farther draws every cascade again
// A kept cascade holds swaying foliage as it swayed when drawn, so it is kept for good only while
// the wind moves foliage less than this many of its texels: no farther than the lit shader's filter
// reads around a point, which blurs a shadow's edge that wide. In stronger wind it is drawn again
// all the time, in kSwayBuildParts parts, its foliage's shadow a few frames late.
inline constexpr float kHeldSwayTexels = kShadowFilterTexels;
inline constexpr int kSwayBuildParts = 2;

// What was drawn of a cascade: as it was fitted, where the nearer ones were, and the matrix the
// lit shader reads it through.
struct KeptCascade {
  Cascade cascade;
  std::array<Vector3, kMaxNearerCascades> nearer{};  // their views' targets
  std::array<float, kMaxNearerCascades> nearer_extents{};
  Vec3 to_sun{};
  float sun_distance = 0.0f;
  int count = 0;
  std::uint64_t frame = 0;  // the frame its drawing began on
  bool drawn = false;
  bool overlaid = false;  // what moves was drawn over it
  Matrix light{};
};

// Whether cascade `cascade` (of `count`) holds swaying foliage in `wind` (see kHeldSwayTexels).
bool holds_sway(const Cascade& cascade, int count, float wind);

// Whether cascade `index` of `used` may be kept once drawn: a far one.
bool keepable(const Cascades& used, int index);

// What to keep of cascade `index` once it is drawn, its drawing begun on `frame` (`used`: the
// frame's cascades).
KeptCascade kept_cascade(const Cascades& used, int index, Vec3 to_sun, std::uint64_t frame);

// What may stay as drawn on `frame`, and from when.
struct KeepMoment {
  Vec3 to_sun{};
  float wind = 0.0f;
  std::uint64_t frame = 0;
};

// Whether cascade `index` may stay as it was drawn (`kept`) instead of being drawn again: a
// keepable one, with the sun and the cascades (`used`: the nearer ones as this frame reads them,
// this one as fitted) where they were, and the foliage's sway held (or drawn recently enough, in a
// wind it cannot hold: see kSwayBuildParts).
bool keeps_cascade(const KeptCascade& kept, const Cascades& used, int index, const KeepMoment& now);

// Whether the next of a kept cascade is to be drawn aside: it or a nearer one drifted kRebuildDrift,
// or it cannot hold the sway in `wind`.
bool wants_rebuild(const KeptCascade& kept, const Cascades& used, int index, float wind);

// In how many parts the next of a kept cascade is drawn aside (see kBuildParts, kSwayBuildParts):
// fewer the faster the cascade moves (`step`, meters the frame before), for the next to be whole,
// and the one after begun from it, before either drifts past kKeptCascadeDrift.
int build_parts(const KeptCascade& kept, float wind, float step);

// A cascade drawn afresh every frame and not the last is looked up only for what the camera sees
// (a kept one is read for a while after, as the camera turns; the last takes everything else): it
// draws only the casters whose shadows may fall there (shadow_reach.hpp).
bool skips_casters_out_of_view(const Cascades& used, int index);
// Meters around what the camera sees, across the sun's view, that cascade `index`'s lookups read:
// its filter and the lookup's offset off the surface, soft edges as wide as the sun (`sun_size`,
// the tangent of its radius) makes them over the sun's whole depth, and the sway in `wind`.
float reach_margin(const Cascades& used, int index, float sun_size, float wind);
inline constexpr float kReachSlack = 0.5f;  // meters more, for what rounding and jitter move
// The first cascade that draws all its casters: the ones before skip those out of view, so a
// reflection, which looks all around, looks up from this one on, and the cascades after it leave
// out only the casters held whole by it or the whole ones between (nearer_cascade).
int first_whole_cascade(const Cascades& used);

// Whether what is in `sphere` lies in a cascade's view, `sun_distance` (Cascades::sun_distance) back.
bool in_cascade(const Cascade& cascade, float sun_distance, const BoundingSphere& sphere);

// Whether a held caster moved, went or settled (`changes`: where) in a kept cascade.
bool held_changed(const KeptCascade& kept, const std::vector<BoundingSphere>& changes);

}  // namespace redgem::render_math
