#include "scene/blade_levels.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace redgem {
namespace {

// Where a level is all drawn: past the fade it crosses over in from the level before.
float all_drawn_from(const std::vector<BladeLevel>& levels, std::size_t at, float fade) {
  return at == 0 ? levels[at].from : levels[at].from + fade;
}

// The level at `at` thins toward the next: done where the next takes over, drawn as it is then.
void thin_toward(std::vector<BladeLevel>& levels, std::size_t at, float fade) {
  BladeLook& look = levels[at].look;
  const BladeLook& next = levels[at + 1].look;
  const float start = all_drawn_from(levels, at, fade);
  look.thin_to = levels[at + 1].from;
  look.thin_from = start + (look.thin_to - start) * kThinStart;
  look.thins_to_switch = true;
  look.kept = static_cast<float>(next.blades) / static_cast<float>(look.blades);
  look.next_segments = next.segments;
}

// The last level thins out to nothing over the field's last `fade` meters.
void thin_to_end(std::vector<BladeLevel>& levels, float end, float fade) {
  BladeLook& look = levels.back().look;
  look.thin_to = end;
  look.thin_from = std::max(end - fade, all_drawn_from(levels, levels.size() - 1, fade));
  look.kept = 0.0f;
}

bool fades_out(float end, float fade) { return fade > 0.0f && std::isfinite(end); }

}  // namespace

void thin_levels(std::vector<BladeLevel>& levels, float end, float fade) {
  if (levels.empty()) return;
  const BladeLook& nearest = levels.front().look;
  for (std::size_t at = 1; at < levels.size(); ++at) {
    BladeLook& look = levels[at].look;
    look.widen = nearest.widen * std::sqrt(static_cast<float>(nearest.blades) / static_cast<float>(look.blades));
  }
  for (std::size_t at = 0; at + 1 < levels.size(); ++at) thin_toward(levels, at, fade);
  if (fades_out(end, fade)) thin_to_end(levels, end, fade);
}

ThinSpan thin_span(const BladeLook& look, float reach) {
  const float to = look.thin_to * reach;
  if (look.thins_to_switch) return {look.thin_from * reach, to};
  return {to - (look.thin_to - look.thin_from), to};
}

}  // namespace redgem
