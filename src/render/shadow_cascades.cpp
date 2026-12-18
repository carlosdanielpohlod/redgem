#include "render/shadow_cascades.hpp"

#include <raymath.h>

#include <algorithm>
#include <cmath>

#include "render/render_math.hpp"

namespace redgem::render_math {
namespace {

constexpr int kTilesAcross = 2;  // cascades share the map as a 2 x 2 grid of tiles
constexpr float kTileSize = 1.0f / static_cast<float>(kTilesAcross);
constexpr float kNearestSlice = 0.1f;  // meters: slices deepen from here (a camera's near plane may be closer)

Cascade single_map(const CascadeCamera& camera, Vec3 to_sun) {
  return {fit_sun_view(camera.position, to_sun), kShadowExtent, {0.0f, 0.0f}, 1.0f};
}

// The cascade of slice `index`, which ends `to` meters along the view: a tile around the camera.
Cascade slice_cascade(const CascadeCamera& camera, Vec3 to_sun, int index, float to, const Cascades& fitted) {
  const float extent = kTwo * slice_reach(camera, to);
  const float texel = extent / static_cast<float>(cascade_texels(fitted.count));
  const int column = index % kTilesAcross;
  const int row = index / kTilesAcross;
  const Vector2 corner{static_cast<float>(column) * kTileSize, static_cast<float>(row) * kTileSize};
  return {snapped_sun_view(camera.position, to_sun, texel, fitted.sun_distance), extent, corner, kTileSize};
}

// Far enough back for the sun to see every caster over the whole shadowed view: its sphere holds
// every slice's.
float sun_distance_for(const CascadeCamera& camera, float distance) {
  return std::max(kShadowSunDistance, slice_reach(camera, distance) + kCastersAbove);
}

// A cascade for each slice of the view, up to `distance` meters.
void fit_slices(Cascades& fitted, const CascadeCamera& camera, Vec3 to_sun, float distance) {
  const CascadeEnds ends = cascade_ends(fitted.count, camera.near, distance);
  for (int i = 0; i < fitted.count; ++i) {
    const auto at = static_cast<std::size_t>(i);
    fitted.cascades[at] = slice_cascade(camera, to_sun, i, ends[at], fitted);
  }
}

constexpr float kSameLength = 1e-5f;  // a share of a length that still counts as the same

bool same_length(float a, float b) { return std::fabs(a - b) <= kSameLength * std::max(a, b); }

bool drifted(Vector3 from, Vector3 to, float limit) { return Vector3Distance(from, to) > limit; }

// Whether the map is still cut as it was and the sun looks the same way.
bool same_setting(const KeptCascade& kept, const Cascades& used, int index, Vec3 to_sun) {
  const Cascade& fitted = used.cascades[static_cast<std::size_t>(index)];
  return kept.count == used.count && same_length(kept.sun_distance, used.sun_distance) &&
         same_length(kept.cascade.extent, fitted.extent) && dot(kept.to_sun, to_sun) >= kSameSunCosine;
}

// Whether a cascade that was at `target`, `extent` across, has moved past `limit` or been cut
// otherwise.
bool moved_or_resized(Vector3 target, float extent, const Cascade& now, float limit) {
  return drifted(target, now.view.target, limit) || !same_length(extent, now.extent);
}

// Whether a nearer cascade has moved past `limit` or been cut otherwise since `kept` left out its
// casters.
bool nearer_changed(const KeptCascade& kept, const Cascades& used, int index, float limit) {
  for (int i = 0; i < index; ++i) {
    const auto at = static_cast<std::size_t>(i);
    if (moved_or_resized(kept.nearer[at], kept.nearer_extents[at], used.cascades[at], limit)) return true;
  }
  return false;
}

// How far a sphere lies from a cascade's view, across it (each way) and along it (from its sun).
struct SunViewPlace {
  float right = 0.0f;
  float up = 0.0f;
  float depth = 0.0f;
};

SunViewPlace place_in(const SunView& view, Vec3 point) {
  const Vector3 axis = Vector3Normalize(Vector3Subtract(view.position, view.target));
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(view.up, axis));
  const Vector3 up = Vector3CrossProduct(axis, right);
  const Vector3 from_target = Vector3Subtract(to_raylib(point), view.target);
  return {Vector3DotProduct(from_target, right), Vector3DotProduct(from_target, up),
          Vector3DotProduct(Vector3Subtract(view.position, to_raylib(point)), axis)};
}

// Whether a place lies within `half` of a view's middle, both ways across it.
bool across_within(const SunViewPlace& place, float half) {
  return std::fabs(place.right) <= half && std::fabs(place.up) <= half;
}

// Whether a sphere `radius` across at a place reaches into the depth a cascade's sun view holds:
// from its near plane to twice `sun_distance` (Cascades::sun_distance).
bool along_within(const SunViewPlace& place, float radius, float sun_distance) {
  const float far = kTwo * sun_distance;
  return place.depth + radius >= static_cast<float>(kShadowNearPlane) && place.depth - radius <= far;
}

// Whether a kept cascade may show the sway as it was when its drawing began: it holds the sway in
// the wind, or was begun no more than two drawings in parts ago (one shown, the next drawn aside).
bool sway_kept(const KeptCascade& kept, const KeepMoment& now) {
  if (holds_sway(kept.cascade, kept.count, now.wind)) return true;
  return now.frame - kept.frame <= static_cast<std::uint64_t>(kTwo * kSwayBuildParts);
}

// Whether a kept cascade, or a nearer one it left casters out against, has moved past `limit`.
bool drifted_past(const KeptCascade& kept, const Cascades& used, int index, float limit) {
  const Vector3 fitted = used.cascades[static_cast<std::size_t>(index)].view.target;
  return drifted(kept.cascade.view.target, fitted, limit) || nearer_changed(kept, used, index, limit);
}

}  // namespace

KeptCascade kept_cascade(const Cascades& used, int index, Vec3 to_sun, std::uint64_t frame) {
  KeptCascade kept;
  kept.cascade = used.cascades[static_cast<std::size_t>(index)];
  kept.to_sun = to_sun;
  kept.sun_distance = used.sun_distance;
  kept.count = used.count;
  kept.frame = frame;
  kept.drawn = true;
  for (int i = 0; i < std::min(index, kMaxNearerCascades); ++i) {
    const Cascade& nearer = used.cascades[static_cast<std::size_t>(i)];
    kept.nearer[static_cast<std::size_t>(i)] = nearer.view.target;
    kept.nearer_extents[static_cast<std::size_t>(i)] = nearer.extent;
  }
  return kept;
}

bool keeps_cascade(const KeptCascade& kept, const Cascades& used, int index, const KeepMoment& now) {
  if (!kept.drawn || !keepable(used, index) || !same_setting(kept, used, index, now.to_sun)) return false;
  return sway_kept(kept, now) && !drifted_past(kept, used, index, kKeptCascadeDrift);
}

bool wants_rebuild(const KeptCascade& kept, const Cascades& used, int index, float wind) {
  return !holds_sway(kept.cascade, kept.count, wind) || drifted_past(kept, used, index, kRebuildDrift);
}

int build_parts(const KeptCascade& kept, float wind, float step) {
  const int most = holds_sway(kept.cascade, kept.count, wind) ? kBuildParts : kSwayBuildParts;
  if (step * static_cast<float>(kTwo * most) <= kKeptCascadeDrift - kRebuildDrift) return most;
  return std::max(1, static_cast<int>((kKeptCascadeDrift - kRebuildDrift) / (kTwo * step)));
}

bool holds_sway(const Cascade& cascade, int count, float wind) {
  const float texel = cascade.extent / static_cast<float>(cascade_texels(count));
  return kSwayPerWind * wind < kHeldSwayTexels * texel;
}

bool keepable(const Cascades& used, int index) { return used.count > index && leaves_out_nearer(index); }

bool skips_casters_out_of_view(const Cascades& used, int index) {
  return index < used.count - 1 && !keepable(used, index);
}

int first_whole_cascade(const Cascades& used) {
  int first = 0;
  while (first < used.count && skips_casters_out_of_view(used, first)) ++first;
  return first;
}

float reach_margin(const Cascades& used, int index, float sun_size, float wind) {
  const Cascade& cascade = used.cascades[static_cast<std::size_t>(index)];
  const float texel = cascade.extent / static_cast<float>(cascade_texels(used.count));
  const float lookup =
      (kShadowFilterTexels + kSpareShadowTexels) * texel + kShadowNormalOffset * cascade_scale(cascade, used.count);
  const auto depth = static_cast<float>(shadow_far_plane(used) - kShadowNearPlane);
  return lookup + sun_size * depth + kSwayPerWind * wind + kReachSlack;
}

bool in_cascade(const Cascade& cascade, float sun_distance, const BoundingSphere& sphere) {
  const SunViewPlace place = place_in(cascade.view, sphere.center);
  return across_within(place, cascade.extent * kHalf + sphere.radius) &&
         along_within(place, sphere.radius, sun_distance);
}

bool held_changed(const KeptCascade& kept, const std::vector<BoundingSphere>& changes) {
  return std::any_of(changes.begin(), changes.end(), [&kept](const BoundingSphere& sphere) {
    return in_cascade(kept.cascade, kept.sun_distance, sphere);
  });
}

CascadeEnds cascade_ends(int count, float near, float distance) {
  near = std::max(near, kNearestSlice);
  CascadeEnds ends{};
  for (int i = 1; i <= count; ++i) {
    const float share = static_cast<float>(i) / static_cast<float>(count);
    const float even = near + (distance - near) * share;
    const float deeper = near * std::pow(distance / near, share);
    ends[static_cast<std::size_t>(i - 1)] = kCascadeSplitBlend * deeper + (1.0f - kCascadeSplitBlend) * even;
  }
  ends[static_cast<std::size_t>(count - 1)] = distance;
  return ends;
}

float slice_reach(const CascadeCamera& camera, float to) {
  // How far a corner of the view lies from its middle, per meter along it.
  const float corner = camera.tan_half_fov * std::sqrt(1.0f + camera.aspect * camera.aspect);
  return to * std::sqrt(1.0f + corner * corner);
}

Cascades fit_cascades(const CascadeCamera& camera, Vec3 to_sun, int count, float distance) {
  Cascades fitted;
  fitted.count = std::clamp(count, 1, kMaxShadowCascades);
  if (fitted.count == 1) {
    fitted.cascades[0] = single_map(camera, to_sun);
    return fitted;
  }
  fitted.sun_distance = sun_distance_for(camera, distance);
  fit_slices(fitted, camera, to_sun, distance);
  return fitted;
}

bool leaves_out_nearer(int cascade) { return cascade >= kSoftShadowCascades; }

double shadow_far_plane(const Cascades& cascades) { return kTwo * static_cast<double>(cascades.sun_distance); }

NearerCascade nearer_cascade(const Cascades& cascades, int nearer, const Matrix& view_projection, int farther,
                             float wind) {
  const Cascade& far = cascades.cascades[static_cast<std::size_t>(farther)];
  const float texel = far.extent / static_cast<float>(cascade_texels(cascades.count));
  const float offset_texels = kShadowNormalOffset * cascade_scale(far, cascades.count) / texel;
  // (Kept a frame, `farther` is read while `nearer` may have moved by up to kKeptCascadeDrift.)
  const float lookup =
      (kShadowFilterTexels + offset_texels + kSpareShadowTexels) * texel + kSwayPerWind * wind + kKeptCascadeDrift;
  const float per_meter = kTwo / cascades.cascades[static_cast<std::size_t>(nearer)].extent;
  const auto depth = static_cast<float>(shadow_far_plane(cascades) - kShadowNearPlane);
  // (Within kShadowFade + kCascadeBlend of its border, `nearer` blends into the cascades after it.)
  const float looked_up = 1.0f - kTwo * (kShadowFade + kCascadeBlend);
  return {view_projection, looked_up - lookup * per_meter, per_meter, kTwo / depth};
}

int cascade_texels(int count) { return count > 1 ? kShadowMapSize / kTilesAcross : kShadowMapSize; }

float cascade_scale(const Cascade& cascade, int count) {
  const float texel = cascade.extent / static_cast<float>(cascade_texels(count));
  return texel / (kShadowExtent / static_cast<float>(kShadowMapSize));
}

float cascade_level_scale(const Cascades& used, int index) {
  const float nearest = cascade_scale(used.cascades.front(), used.count);
  const float own = cascade_scale(used.cascades[static_cast<std::size_t>(index)], used.count);
  return nearest > 0.0f ? std::max(own / nearest, 1.0f) : 1.0f;
}

}  // namespace redgem::render_math
