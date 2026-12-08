#pragma once

// Levels of detail chosen by how big an object looks (GameObject::screen_level): the sizes on
// screen turned into the distances it is drawn at, for the view's field of view. Pure: no window
// needed, so it can be tested.

#include <limits>
#include <optional>

#include "scene/scene.hpp"

namespace redgem::render_math {

// Made levels switching at the distances they were made for: the best quality's.
inline constexpr float kFullReach = 1.0f;

// The distances from the camera an object is drawn at, in meters, and over how many of them it
// fades out before `to` (and in after a `from` above 0) through the dither; 0: it does not fade.
struct DrawnRange {
  float from = 0.0f;
  float to = std::numeric_limits<float>::infinity();
  float fade = 0.0f;
  bool switch_in = false;   // `from` is where it takes over from a nearer level (see level_span.hpp)
  bool switch_out = false;  // `to` is where a farther level takes over
};

// An object's own range (`visible_from`, `visible_to`) narrowed to where its level of detail is
// drawn. `scale` is the longest axis of its world scale; `tan_half_fov` the tangent of half the
// view's vertical field of view. The level that replaces it farther away starts `fade` meters
// before it ends, so the two cross over with complementary pixels. A level made as the game loaded
// (ScreenLevel::made) switches at `made_reach` of its distances (QualityCaps::level_detail).
DrawnRange drawn_range(const GameObject& object, float scale, float tan_half_fov, float made_reach = kFullReach);

// The longest axis of a scale (a mirrored one counts as long as its size).
float longest_axis(Vec3 scale);

// An object's mesh and its impostor cross-fade over this share of where the impostor takes over
// (or over the object's own fade, when wider; only over that fade for a level that took over from
// a nearer one, as both its ends share it).
inline constexpr float kImpostorFadeShare = 0.1f;

// An object's range split where its impostor takes over (ImpostorDesc::from, once the mesh has
// faded in): its mesh's, to there and faded out over the cross-fade, and its impostor's, from
// there to where the object ends. No impostor's when none is asked for or it would start too late
// to finish fading in.
struct ImpostorSplit {
  DrawnRange mesh;
  std::optional<DrawnRange> impostor;
};
ImpostorSplit split_at_impostor(DrawnRange range, const ImpostorDesc& impostor);

}  // namespace redgem::render_math
