// Copies scattered in great numbers (Scatter, scene/scatter.hpp): their records, written once
// whenever the scene's sets change, cell by cell, and the cells each pass sees.

#include "render/renderer_impl.hpp"

#include "render/instance_records.hpp"

namespace redgem {
namespace {

// A copy's own tint, on top of its set's.
Vec3 copy_tint(const ScatterSet& set, std::size_t copy) {
  return copy < set.tints.size() ? hadamard(set.tint, set.tints[copy]) : set.tint;
}

// Whether a pass draws a set's copies: it casts a shadow when the pass is the shadow map's, and is
// among the casters a kept cascade's pass draws (scattered copies stand still).
bool set_seen(const render_math::ScatterLayout& layout, const render_math::View& view, bool depth_pass) {
  return render_detail::casts_into(layout.cast_shadow, depth_pass) && render_math::draws_caster(view, false);
}

}  // namespace

void Renderer::Impl::lay_out_scattered(const Scattered& scattered) {
  const render_detail::ScatterQuality wanted{quality.scatter_density, quality.scatter_distance};
  if (!laid_out_as(scattered.version(), wanted)) lay_out_sets(scattered, wanted);
  if (covers_stale) lay_out_ground_covers();
}

void Renderer::Impl::lay_out_sets(const Scattered& scattered, const render_detail::ScatterQuality& wanted) {
  scatter_version = scattered.version();
  scatter_quality = wanted;
  temporal.history_valid = false;  // every object's record moves: none would find its last frame's
  kept_cascades = {};              // nor would the shadows they held
  scatter_layouts.clear();
  cover_sources.clear();
  covers_stale = true;
  std::size_t next = 0;
  for (const ScatterSet& set : scattered.sets()) next = lay_out_set(set, next);
  scattered_records = next;
}

std::size_t Renderer::Impl::lay_out_set(const ScatterSet& authored, std::size_t first) {
  const ScatterSet set = render_math::thinned_set(authored, scatter_quality.density, scatter_quality.reach);
  add_cover_source(set);
  for (const ScatterLevel& level : scatter_levels(set)) first = lay_out_level(set, level, first);
  return first;
}

bool Renderer::Impl::laid_out_as(std::uint64_t version, const render_detail::ScatterQuality& wanted) const {
  return version == scatter_version && wanted.density == scatter_quality.density &&
         wanted.reach == scatter_quality.reach;
}

std::size_t Renderer::Impl::lay_out_level(const ScatterSet& set, const ScatterLevel& level, std::size_t first) {
  if (!is_index_of(level.mesh, meshes.size())) return first;
  std::vector<std::size_t> order;
  const Bounds& bounds = mesh_bounds[static_cast<std::size_t>(level.mesh)];
  scatter_layouts.push_back(render_math::lay_out_level(set, level, bounds, first, order));
  render_math::InstanceLook look{set.tint, render_math::kNoBones, level.from, level.to, set.fade, set.normals_up};
  look.sway = set.sways ? render_math::kSways : render_math::kStill;
  for (std::size_t at = 0; at < order.size(); ++at) {
    look.tint = copy_tint(set, order[at]);
    render_math::write_instance(texels, first + at, render_math::model_matrix(set.places[order[at]]), look);
  }
  return first + order.size();
}

void Renderer::Impl::gather_scattered(const render_math::View& view, bool depth_pass) {
  for (const render_math::ScatterLayout& layout : scatter_layouts) {
    if (set_seen(layout, view, depth_pass)) render_math::gather_set(batches, view, layout);
  }
}

}  // namespace redgem
