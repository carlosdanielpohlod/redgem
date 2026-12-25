#include "app/sound_walls.hpp"

namespace redgem {

bool static_body_between(const PhysicsWorld& physics, Vec3 from, Vec3 to) {
  return physics.static_between(from, to);
}

}  // namespace redgem
