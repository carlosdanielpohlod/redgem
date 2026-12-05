#include "render/level_span.hpp"

#include <algorithm>

namespace redgem::render_math {
LevelSpan scaled(LevelSpan span, float scale) {
  if (scale <= 0.0f) return span;
  if (span.switch_in) span.from /= scale;
  if (span.switch_out) span.to /= scale;
  return span;
}

LevelSpan widened(LevelSpan span, float margin) {
  span.from = std::max(0.0f, span.from - margin);
  span.to += margin;
  return span;
}

float said_from(const LevelSpan& span) { return span.switch_in ? -span.from : span.from; }

float said_to(const LevelSpan& span) { return span.switch_out ? -span.to : span.to; }

}  // namespace redgem::render_math
