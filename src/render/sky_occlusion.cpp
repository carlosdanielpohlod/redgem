#include "render/sky_occlusion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace redgem::render_math {
namespace {

// The golden angle (radians): each view turned this far round from the last spreads them evenly.
constexpr float kGoldenAngle = 2.39996323f;

// How far `a` is from `b` across the ground (heights left out).
float ground_distance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }

int first_never_drawn(const SkyViews& views) {
  for (int i = 0; i < kSkyViews; ++i) {
    if (!views.drawn[static_cast<std::size_t>(i)]) return i;
  }
  return kNoSkyView;
}

// Of the views too far from `eye` to be kept, the one drawn round the middle farthest from it.
int farthest_stale(const SkyViews& views, Vec3 eye) {
  int farthest = kNoSkyView;
  float most = 0.0f;
  for (int i = 0; i < kSkyViews; ++i) {
    const Vec3 middle = views.middles[static_cast<std::size_t>(i)];
    const float away = length(middle - eye);
    if (sky_view_stale(middle, eye) && away > most) {
      most = away;
      farthest = i;
    }
  }
  return farthest;
}

}  // namespace

Vec3 sky_view_direction(int view) {
  // Evenly in height (sine) is evenly over the sphere's area.
  const float share = (static_cast<float>(view) + kHalf) / static_cast<float>(kSkyViews);
  const float height = 1.0f - share * (1.0f - kLowestSkyView);
  const float across = std::sqrt(std::max(1.0f - height * height, 0.0f));
  const float turn = static_cast<float>(view) * kGoldenAngle;
  return {across * std::cos(turn), height, across * std::sin(turn)};
}

bool sky_view_stale(Vec3 middle, Vec3 eye) {
  return ground_distance(middle, eye) > kSkyViewMove || std::fabs(middle.y - eye.y) > kSkyViewClimb;
}

int sky_view_due(const SkyViews& views, Vec3 eye) {
  const int missing = first_never_drawn(views);
  if (missing != kNoSkyView) return missing;
  const int stale = farthest_stale(views, eye);
  if (stale != kNoSkyView) return stale;
  return views.frames_since + 1 >= kSkyRefreshFrames ? views.next_refresh : kNoSkyView;
}

bool sky_view_this_frame(const SkyViews& views) {
  if (!views.drawn.front()) return views.frames_since + 1 >= kSkySettleFrames;
  if (!views.drawn.back()) return true;
  return views.frames_since + 1 >= kSkyDrawGap;
}

void note_sky_view(SkyViews& views, int view, Vec3 eye) {
  if (view == kNoSkyView) {
    ++views.frames_since;
    return;
  }
  const auto at = static_cast<std::size_t>(view);
  views.middles[at] = eye;
  views.drawn[at] = true;
  views.frames_since = 0;
  if (view == views.next_refresh) views.next_refresh = (view + 1) % kSkyViews;
}

void redraw_sky_views(SkyViews& views) {
  // (Moved far off, each is stale wherever the eye is.)
  const Vec3 far_off{0.0f, std::numeric_limits<float>::max(), 0.0f};
  for (std::size_t i = 0; i < views.middles.size(); ++i) {
    if (views.drawn[i]) views.middles[i] = far_off;
  }
}

SkyTile sky_tile(int view) {
  const float tile = 1.0f / static_cast<float>(kSkyTilesAcross);
  const int column = view % kSkyTilesAcross;
  const int row = view / kSkyTilesAcross;  // whole rows down the atlas
  return {static_cast<float>(column) * tile, static_cast<float>(row) * tile};
}

}  // namespace redgem::render_math
