// See-through surfaces (see material_alpha.hpp): after the opaque ones, the parts of blended
// materials that are not nearly opaque, object by object, the farthest first, mixed with what is
// behind them and writing no depth (but a lake's or river's water, which comes out opaque and goes
// first). Scattered copies are sorted with them cell by cell.

#include "render/renderer_impl.hpp"

#include <algorithm>

#include "scene/flowing_water.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::AlphaPass;

float distance_squared(Vec3 a, Vec3 b) {
  const Vec3 apart = a - b;
  return dot(apart, apart);
}

// Whether water drawn in `pass` keeps its depth (see draw_water_surface): not a layer of it.
bool keeps_water_depth(AlphaPass pass, const UnderwaterView& view, const WaterDesc& water) {
  return pass == AlphaPass::SeeThrough && underwater_amount(view) <= 0.0f && !water_layer(water.flow);
}

// Whether water drawn in `pass` is a falling sheet, which the camera's ambient occlusion shades.
bool shaded_water_layer(AlphaPass pass, const WaterDesc& water) {
  return pass == AlphaPass::SeeThrough && water.flow == WaterFlow::Fall;
}

const WaterDesc* water_of(const GpuPrimitive& part, const std::vector<MaterialDesc>& factors) {
  if (!is_index_of(part.material, factors.size())) return nullptr;
  const WaterDesc& water = factors[static_cast<std::size_t>(part.material)].water;
  return water.enabled ? &water : nullptr;
}

// Whether a part of the mesh is water that comes out opaque, a lake's or a river's (not a layer):
// the mesh is drawn before every other see-through thing (see SeeThroughDraw::water).
bool opaque_water_mesh(const std::vector<GpuPrimitive>& parts, const std::vector<MaterialDesc>& factors) {
  return std::any_of(parts.begin(), parts.end(), [&factors](const GpuPrimitive& part) {
    const WaterDesc* water = water_of(part, factors);
    return water != nullptr && !water_layer(water->flow);
  });
}

bool marked(const std::vector<bool>& marks, int index) {
  return is_index_of(index, marks.size()) && marks[static_cast<std::size_t>(index)];
}

}  // namespace

void Renderer::Impl::draw_see_through(std::size_t first, Vec3 viewer) {
  gather_see_through(first, viewer);
  render_math::sort_back_to_front(see_through);
  if (camera_see_through) see_under_water();
  if (see_through.empty()) return;
  draw_see_through_pass(&Impl::draw_sorted_see_through);
}

void Renderer::Impl::draw_see_through_pass(void (Impl::*draw)(ObjectPass&)) {
  ObjectPass pass{begin_mesh_pass(shader, lit_instance_slot),
                  lit_uniforms.skinned,
                  lit_morph_locations(),
                  AlphaPass::SeeThrough,
                  {}};
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDisableDepthMask();
  (this->*draw)(pass);
  finish_lit_pass(pass);
  rlEnableDepthMask();
  end_mesh_pass();
}

// Water draws what it lets through from a copy of the picture made before it: the see-through
// things under it are drawn in that picture first, and then left out where it covers them.
void Renderer::Impl::see_under_water() {
  if (sees_under_water()) {
    draw_see_through_pass(&Impl::draw_under_water);
    draw_particles_under_water();
  }
  if (lit_features.water) capture_water_background();
}

// (Seen from under the water, its surface keeps no depth and what is under it shows anyway.)
bool Renderer::Impl::sees_under_water() const {
  return lit_features.water && underwater_amount(underwater) <= 0.0f &&
         render_math::water_and_more(see_through, has_particles(frame_particles.system));
}

// The particles where they are behind the water's surface, glowing ones too (added to the picture
// itself, not gathered: the water shows them). Temporal anti-aliasing's cover needs nothing more:
// the water over them covers its pixels whole there (see the motion shader).
void Renderer::Impl::draw_particles_under_water() {
  if (!has_particles(frame_particles.system)) return;
  prepare_particles(*frame_particles.system, frame_particles.camera);
  begin_particles();
  bind_for_the_frame(particle_shader, particle_uniforms.water_front, kWaterBackgroundSlot, water_front.depth.id);
  send(particle_shader, particle_uniforms.below_water, render_math::kOn);
  draw_particle_runs(false);
  draw_particle_runs(true);
  send(particle_shader, particle_uniforms.below_water, render_math::kOff);
  rlSetBlendMode(BLEND_ALPHA);
  rlEnableBackfaceCulling();
  rlEnableDepthMask();
}

// The see-through things (not the water) where they are behind the water's surface, from the eye.
void Renderer::Impl::draw_under_water(ObjectPass& pass) {
  draw_water_front(pass);
  bind_for_the_frame(shader, lit_uniforms.water_front, kWaterDepthSlot, water_front.depth.id);
  send(shader, lit_uniforms.below_water, render_math::kOn);
  drawing_under_water = true;
  draw_sorted_see_through(pass);
  drawing_under_water = false;
  send(shader, lit_uniforms.below_water, render_math::kOff);
}

// The depth of the water that comes out opaque, apart, with its waves (no colors).
void Renderer::Impl::draw_water_front(ObjectPass& pass) {
  ensure_water_front_target();
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(water_front.id);
  rlEnableDepthMask();  // (before the clear, which leaves the depth alone while its writes are off)
  rlClearScreenBuffers();
  set_color_writes(false);
  send(shader, lit_uniforms.depth_only, render_math::kOn);
  for (const render_math::SeeThroughDraw& draw : see_through) {
    if (draw.water) draw_water_front_copies(draw, pass);
  }
  send(shader, lit_uniforms.depth_only, render_math::kOff);
  set_color_writes(true);
  rlDisableDepthMask();
  rlEnableFramebuffer(drawing_framebuffer());
}

void Renderer::Impl::draw_water_front_copies(const render_math::SeeThroughDraw& draw, ObjectPass& pass) {
  const InstanceRun run{slots.id, draw.first, draw.count};
  face_by_winding(draw.mirrored, pass);
  use_level_range(draw.range, pass);
  use_mesh_shape(draw.mesh, pass);
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(draw.mesh)]) {
    const WaterDesc* water = water_of(part, material_factors);
    if (water != nullptr && !water_layer(water->flow)) draw_water_copies(part, run, pass);
  }
}

void Renderer::Impl::draw_sorted_see_through(ObjectPass& pass) {
  send_size_angle(pass.meshes.shader, size_angle_drawn);
  for (const render_math::SeeThroughDraw& draw : see_through) draw_see_through_copies(draw, pass);
  use_level_range(render_math::kOwnRange, pass);  // (what draws after the pass reads its records')
  send_size_angle(pass.meshes.shader, kNoSizeFade);
}

void Renderer::Impl::gather_see_through(std::size_t first, Vec3 viewer) {
  see_through.clear();
  see_through_slots_first = first;
  if (!any_see_through) return;
  for (const render_math::InstanceBatch& batch : batches.batches()) {
    if (has_see_through(batch.mesh)) add_see_through(batch, first, viewer);
  }
  for (render_math::SeeThroughDraw& draw : see_through) draw.water = marked(opaque_water_meshes, draw.mesh);
}

// (An impostor is never see-through: it is cut out.)
bool Renderer::Impl::has_see_through(int mesh) const {
  return is_index_of(mesh, see_through_meshes.size()) && see_through_meshes[static_cast<std::size_t>(mesh)];
}

void Renderer::Impl::note_see_through_meshes() {
  see_through_meshes.clear();
  for (const std::vector<GpuPrimitive>& parts : meshes) {
    see_through_meshes.push_back(std::any_of(parts.begin(), parts.end(), [this](const GpuPrimitive& part) {
      return render_math::drawn_see_through(factors_of(part.material));
    }));
  }
  any_see_through = std::find(see_through_meshes.begin(), see_through_meshes.end(), true) != see_through_meshes.end();
  opaque_water_meshes.clear();
  for (const std::vector<GpuPrimitive>& parts : meshes)
    opaque_water_meshes.push_back(opaque_water_mesh(parts, material_factors));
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
  use_mesh_shape(draw.mesh, pass);
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(draw.mesh)]) {
    if (!render_math::drawn_see_through(factors_of(part.material))) continue;
    if (!factors_of(part.material).water.enabled)
      draw_primitive(part, run, pass);
    else if (!drawing_under_water)
      draw_water_surface(part, run, pass);
  }
}

// Water comes out opaque (it draws what it lets through itself), so it keeps its depth: what reads
// the depth after it (ambient occlusion above all) then finds the surface, not the bottom below.
// Not seen from under the water, where the water's fog reads the depth as how far one sees.
// A layer of water in the camera's view reads its ambient occlusion where it is drawn (that of the
// rock it falls down, close behind it), so a sheet in a gorge is not lit by the whole sky.
void Renderer::Impl::draw_water_surface(const GpuPrimitive& primitive, const InstanceRun& run, ObjectPass& pass) {
  const WaterDesc& water = factors_of(primitive.material).water;
  const bool keeps_depth = keeps_water_depth(pass.alpha, underwater, water);
  const bool shaded = camera_see_through && shaded_water_layer(pass.alpha, water);
  if (keeps_depth) rlEnableDepthMask();
  if (shaded) begin_screen_shade(screen_shade_view);
  draw_water_copies(primitive, run, pass);
  if (shaded) end_screen_shade();
  if (keeps_depth) rlDisableDepthMask();
}

}  // namespace redgem
