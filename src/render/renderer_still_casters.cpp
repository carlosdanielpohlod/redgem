// Which of the frame's objects stand still and which move, for the far shadow cascades kept from
// frame to frame (see still_casters.hpp and renderer_shadows.cpp).

#include "render/renderer_impl.hpp"

namespace redgem {
namespace {

// Whether what an object's sight says puts it in the sun's shadows (drawn at all, casting one).
bool casts_sun_shadow(const render_detail::ObjectSight& sight) {
  return sight.drawn && sight.cast_shadow && !sight.view_model;
}

}  // namespace

void Renderer::Impl::start_caster_notes(std::size_t count) {
  caster_changes.clear();
  moving_casters = false;
  for (std::size_t slot = count; slot < caster_states.size(); ++slot) {
    render_math::note_no_caster(caster_states[slot], shadow_frame, caster_changes);
  }
  caster_states.resize(count);
}

void Renderer::Impl::leave_slot(std::size_t slot) {
  record_owners[slot] = kNoHandle;
  render_math::note_no_caster(caster_states[slot], shadow_frame, caster_changes);
}

void Renderer::Impl::note_caster(const Scene& scene, const GameObject& object, bool animated) {
  const auto slot = static_cast<std::size_t>(object.id);
  ObjectSight& sight = sights[slot];
  render_math::CasterState& state = caster_states[slot];
  if (!casts_sun_shadow(sight)) {
    render_math::note_no_caster(state, shadow_frame, caster_changes);
    return;
  }
  const render_math::CasterLook look{scene.handle(object.id), worlds[slot], object.mesh, sight.sight.sphere, animated};
  sight.moving = render_math::note_caster(state, look, shadow_frame, caster_changes);
  if (sight.moving) moving_casters = true;
}

}  // namespace redgem
