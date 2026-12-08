#include "render/screen_levels.hpp"

#include <algorithm>
#include <cmath>

namespace redgem::render_math {
namespace {

bool has_level(const ScreenLevel& level, float tan_half_fov) { return level.radius > 0.0f && tan_half_fov > 0.0f; }

// The tangent a level is judged by: a made level's distances are `made_reach` of what the view's
// would give (the same object looks bigger through a narrower view).
float judged_tan(const ScreenLevel& level, float tan_half_fov, float made_reach) {
  return level.made && made_reach > 0.0f ? tan_half_fov / made_reach : tan_half_fov;
}

// How far a sphere of `radius` is when it covers `size` of the view's height.
float distance_at(float size, float radius, float tan_half_fov) { return radius / (size * tan_half_fov); }

}  // namespace

DrawnRange drawn_range(const GameObject& object, float scale, float view_tan_half_fov, float made_reach) {
  DrawnRange range{object.visible_from, object.visible_to};
  const ScreenLevel& level = object.screen_level;
  if (!has_level(level, view_tan_half_fov)) return range;
  const float tan_half_fov = judged_tan(level, view_tan_half_fov, made_reach);
  const float radius = level.radius * scale;
  range.fade = level.fade * radius / tan_half_fov;
  const float handed_over = level.from > 0.0f ? distance_at(level.from, radius, tan_half_fov) : range.to;
  range.switch_out = handed_over < range.to;
  range.to = std::min(range.to, handed_over);
  const float took_over = std::isfinite(level.to) ? distance_at(level.to, radius, tan_half_fov) - range.fade : 0.0f;
  range.switch_in = took_over > range.from;
  range.from = std::max(range.from, took_over);
  return range;
}

ImpostorSplit split_at_impostor(DrawnRange range, const ImpostorDesc& impostor) {
  if (!impostor.on()) return {range, std::nullopt};
  // (A level that took over from a nearer one keeps its fade: it is faded in over it.)
  const float fade = range.switch_in ? range.fade : std::max(range.fade, impostor.from * kImpostorFadeShare);
  const float from = std::max(impostor.from, range.from > 0.0f ? range.from + fade : range.from);
  if (from + fade >= range.to) return {range, std::nullopt};
  const DrawnRange far{from, range.to, fade, true, range.switch_out};
  range.to = from + fade;
  range.fade = fade;
  range.switch_out = true;
  return {range, far};
}

float longest_axis(Vec3 scale) { return std::max({std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z)}); }

}  // namespace redgem::render_math
