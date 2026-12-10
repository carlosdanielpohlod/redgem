#pragma once

// The fine mist drifting up from where a waterfall lands (Waterfall.new's, ruby/engine/waterfall.rb):
// big, faint, soft puffs that grow and thin out as they rise and drift apart, lit by the scene like
// everything else. Each is so faint that the many over each other near the foot make a haze the
// exposure handles, not a white blob. Pure: no window needed.

#include "scene/particles.hpp"

namespace redgem {

// The mist's puffs, as an emitter at the foot lets them out: `rate` a second.
struct FallMist {
  ParticleBurst burst;
  float rate = 0.0f;
};

// How opaque the mist is, of its usual: 0 (none) to 1 (as usual).
inline constexpr float kFullMist = 1.0f;

// The mist, its puffs `opacity` (0 to 1) as opaque as usual.
FallMist fall_mist(float opacity = kFullMist);

}  // namespace redgem
