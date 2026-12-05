#pragma once

// The distances a level of detail is drawn at, and which of its ends hand it over to another
// level. Those ends move with a pass's level scale, its bias: the shadow maps and the reflection
// take coarser levels than the picture does. The ends where a set of copies or an object starts or
// stops being drawn stay put. Pure: no window needed, so it can be tested.

#include <limits>

namespace redgem::render_math {

// A pass judging every copy as far as it is (the picture itself; see LevelDetail in
// render/quality.hpp for the shadow maps' and the reflection's).
inline constexpr float kNoLevelBias = 1.0f;

struct LevelSpan {
  float from = 0.0f;
  float to = std::numeric_limits<float>::infinity();
  bool switch_in = false;   // `from` is where it takes over from a nearer level
  bool switch_out = false;  // `to` is where a farther level takes over
};

// The span a pass with level scale `scale` draws over (each switch end divided by it: the pass
// judges a copy `scale` times as far as it is).
LevelSpan scaled(LevelSpan span, float scale);

// The span `margin` meters wider at each end (never nearer than 0): a copy judged by its middle
// while its shader judges it by its origin.
LevelSpan widened(LevelSpan span, float margin);

// How a record (or a level drawn from another's records) says each end to the shaders: a switch
// end as its negative, so that the shader moves it with the pass's level scale.
float said_from(const LevelSpan& span);
float said_to(const LevelSpan& span);

}  // namespace redgem::render_math
