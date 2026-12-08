// See-through surfaces (see material_alpha.hpp): after the opaque ones, the parts of blended
// materials that are not nearly opaque, object by object, the farthest first, mixed with what is
// behind them and writing no depth (but water, which comes out opaque). Scattered copies are sorted
// with them cell by cell.

#include "render/renderer_impl.hpp"

#include <algorithm>

namespace redgem {
namespace {

using namespace render_detail;
using render_math::AlphaPass;

float distance_squared(Vec3 a, Vec3 b) {
  const Vec3 apart = a - b;
  return dot(apart, apart);
}

// Whether water drawn in `pass` keeps its depth (see draw_water_surface).
bool keeps_water_depth(AlphaPass pass, const UnderwaterView& view) {
  return pass == AlphaPass::SeeThrough && underwater_amount(view) <= 0.0f;
}

}  // namespace

void Renderer::Impl::draw_see_through(std::size_t first, Vec3 viewer) {
  gather_see_through(first, viewer);
  if (see_through.empty()) return;
  render_math::sort_back_to_front(see_through);
  ObjectPass pass{begin_mesh_pass(shader, lit_instance_slot),
                  lit_uniforms.skinned,
                  lit_morph_locations(),
                  AlphaPass::SeeThrough,
                  {}};
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDisableDepthMask();
  draw_sorted_see_through(pass);
  finish_lit_pass(pass);
  rlEnableDepthMask();
  end_mesh_pass();
}

void Renderer::Impl::draw_sorted_see_through(ObjectPass& pass) {
  for (const render_math::SeeThroughDraw& draw : see_through) draw_see_through_copies(draw, pass);
  use_level_range(render_math::kOwnRange, pass);  // (what draws after the pass reads its records')
}

void Renderer::Impl::gather_see_through(std::size_t first, Vec3 viewer) {
  see_through.clear();
  see_through_slots_first = first;
  if (!any_see_through) return;
  for (const render_math::InstanceBatch& batch : batches.batches()) {
    if (has_see_through(batch.mesh)) add_see_through(batch, first, viewer);
  }
}

bool Renderer::Impl::has_see_through(int mesh) const { return see_through_meshes[static_cast<std::size_t>(mesh)]; }

void Renderer::Impl::note_see_through_meshes() {
  see_through_meshes.clear();
  for (const std::vector<GpuPrimitive>& parts : meshes) {
    see_through_meshes.push_back(std::any_of(parts.begin(), parts.end(), [this](const GpuPrimitive& part) {
      return render_math::drawn_see_through(factors_of(part.material));
    }));
  }
  any_see_through = std::find(see_through_meshes.begin(), see_through_meshes.end(), true) != see_through_meshes.end();
}

// The objects of a batch one by one, at the distance of their middle; the scattered copies after
// them (their records come before every object's) cell by cell.
void Renderer::Impl::add_see_through(const render_math::InstanceBatch& batch, std::size_t first, Vec3 viewer) {
  const std::vector<float>& records = batches.slots();
  std::size_t copy = 0;
  for (; copy < batch.count; ++copy) {
    const auto record = static_cast<std::size_t>(records[batch.first + copy]);
    if (record < scattered_records) break;
    const Vec3 middle = sights[record - scattered_records].sight.sphere.center;
    see_through.push_back(
        {distance_squared(middle, viewer), batch.mesh, first + batch.first + copy, 1, batch.mirrored});
  }
  const render_math::GatheredRun scattered{batch.mesh, batch.first + copy, batch.count - copy, first, batch.range};
  render_math::add_see_through_cells(see_through, records, scatter_layouts, scattered, viewer);
}

void Renderer::Impl::draw_see_through_copies(const render_math::SeeThroughDraw& draw, ObjectPass& pass) {
  const InstanceRun run{slots.id, draw.first, draw.count};
  face_by_winding(draw.mirrored, pass);
  use_level_range(draw.range, pass);
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(draw.mesh)]) {
    if (!render_math::drawn_see_through(factors_of(part.material))) continue;
    if (factors_of(part.material).water.enabled)
      draw_water_surface(part, run, pass);
    else
      draw_primitive(part, run, pass);
  }
}

// Water comes out opaque (it draws what it lets through itself), so it keeps its depth: what reads
// the depth after it (ambient occlusion above all) then finds the surface, not the bottom below.
// Not seen from under the water, where the water's fog reads the depth as how far one sees.
void Renderer::Impl::draw_water_surface(const GpuPrimitive& primitive, const InstanceRun& run, ObjectPass& pass) {
  const bool keeps_depth = keeps_water_depth(pass.alpha, underwater);
  if (keeps_depth) rlEnableDepthMask();
  draw_water_copies(primitive, run, pass);
  if (keeps_depth) rlDisableDepthMask();
}

}  // namespace redgem
