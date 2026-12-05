#include "render/still_casters.hpp"

namespace redgem::render_math {
namespace {

bool same(Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool same(Quat a, Quat b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }
bool same(const Transform& a, const Transform& b) {
  return same(a.position, b.position) && same(a.rotation, b.rotation) && same(a.scale, b.scale);
}

// Whether an object casts the very shadow it did the frame before.
bool unchanged(const CasterState& state, const CasterLook& look) {
  return !look.animated && state.owner == look.owner && state.mesh == look.mesh && same(state.world, look.world);
}

// Whether the kept cascades drawn before `frame` may hold the caster.
bool held_before(const CasterState& state, std::uint64_t frame) { return frame > 0 && settled(state, frame - 1); }

// Whether the caster settles on `frame`: from now on the kept cascades hold it.
bool settles_on(const CasterState& state, std::uint64_t frame) {
  return settled(state, frame) && !held_before(state, frame);
}

}  // namespace

bool settled(const CasterState& state, std::uint64_t frame) {
  return state.still_since != 0 && frame >= state.still_since + kSettleFrames;
}

bool note_caster(CasterState& state, const CasterLook& look, std::uint64_t frame,
                 std::vector<BoundingSphere>& changes) {
  if (!unchanged(state, look)) {
    if (held_before(state, frame)) changes.push_back(state.sphere);  // its shadow stands where it was
    state = {look.owner, look.world, look.mesh, look.sphere, frame};
    return true;
  }
  state.sphere = look.sphere;
  if (settles_on(state, frame)) changes.push_back(look.sphere);
  return !settled(state, frame);
}

void note_no_caster(CasterState& state, std::uint64_t frame, std::vector<BoundingSphere>& changes) {
  if (held_before(state, frame)) changes.push_back(state.sphere);
  state = CasterState{};
}

}  // namespace redgem::render_math
