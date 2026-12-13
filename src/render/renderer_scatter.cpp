// Copies scattered in great numbers (Scatter, scene/scatter.hpp): their records, written once
// whenever the scene's sets change, cell by cell, one a copy whatever its levels of detail, and
// the cells each pass sees.

#include "render/renderer_impl.hpp"

#include <algorithm>
#include <tuple>

#include "render/crown_shade.hpp"
#include "render/instance_records.hpp"

namespace redgem {
namespace {

constexpr float kOn = 1.0f;
constexpr float kOff = 0.0f;
constexpr int kNoLayout = -1;

// A copy's own tint, on top of its set's.
Vec3 copy_tint(const ScatterSet& set, std::size_t copy) {
  return copy < set.tints.size() ? hadamard(set.tint, set.tints[copy]) : set.tint;
}

// Whether a pass draws a set's copies: it casts a shadow when the pass is the shadow map's, is
// among the casters a kept cascade's pass draws (scattered copies stand still), and is no blade
// field when the pass leaves those out.
bool set_seen(const render_math::ScatterLayout& layout, const render_math::View& view, bool depth_pass) {
  return render_detail::casts_into(layout.cast_shadow, depth_pass) && render_math::draws_caster(view, false) &&
         render_math::draws_blades(view, layout.blades);
}

// The distances of a level drawn from another's records, as the shaders take them.
Vector4 range_of(const render_math::LevelSpan& span, float fade) {
  return {render_math::said_from(span), render_math::said_to(span), fade, kOn};
}

// What the records of one of a set's own levels say besides where each copy is (its tint after).
render_math::InstanceLook level_look(const ScatterSet& set, const render_math::LevelSpan& span) {
  render_math::InstanceLook look{
      set.tint, render_math::kNoBones, render_math::said_from(span), render_math::said_to(span),
      set.fade, set.normals_up};
  look.sway = set.sways ? render_math::kSways : render_math::kStill;
  look.glow = set.glow;
  return look;
}

// The layout of one of a set's own levels drawn as a level made for it: the same records and
// cells, with its own mesh and distances.
render_math::ScatterLayout made_layout(render_math::ScatterLayout layout, const render_math::DrawnLevel& level,
                                       int range) {
  layout.mesh = level.mesh;
  layout.visible_from = level.span.from;
  layout.visible_to = level.span.to;
  layout.switch_in = level.span.switch_in;
  layout.switch_out = level.span.switch_out;
  layout.range = range;
  return layout;  // (a blade field's made level is the field's too: `blades` stays)
}

// The first of a set's own levels laid out, whose records every level draws: none yet when none is.
int records_holder(const std::vector<int>& own) {
  const auto found = std::find_if(own.begin(), own.end(), [](int layout) { return layout != kNoLayout; });
  return found == own.end() ? kNoLayout : *found;
}

}  // namespace

void Renderer::Impl::lay_out_scattered(const Scattered& scattered) {
  if (laid_out_tan <= 0.0f) laid_out_tan = view_tan_half_fov;  // (set anew whenever the sets are laid out)
  const render_detail::ScatterQuality wanted{quality.scatter_density, quality.scatter_distance,
                                             level_detail_of(quality).made_reach,
                                             render_math::sharp_view_height(hdr.texture.height)};
  if (!laid_out_as(scattered.version(), wanted)) lay_out_sets(scattered, wanted);
  if (covers_stale) lay_out_ground_covers();
}

void Renderer::Impl::lay_out_sets(const Scattered& scattered, const render_detail::ScatterQuality& wanted) {
  scatter_version = scattered.version();
  scatter_quality = wanted;
  if (view_tan_half_fov > 0.0f) laid_out_tan = view_tan_half_fov;
  mesh_triangles = triangle_counts();
  forget_layouts();
  planted_meshes.clear();
  std::size_t next = 0;
  for (const ScatterSet& set : scattered.sets()) {
    plant_set(set);
    next = lay_out_set(set, next);
  }
  scattered_records = next;
  scatter_ranges = level_ranges.size();
  refresh_material_factors();
}

void Renderer::Impl::forget_layouts() {
  level_ranges.clear();
  temporal.history_valid = false;  // every object's record moves: none would find its last frame's
  forget_kept_cascades();          // nor would the shadows they held
  scatter_layouts.clear();
  cover_sources.clear();
  covers_stale = true;
}

// Every mesh a set may draw, at any quality: its own, its lighter ones, and their levels of detail.
void Renderer::Impl::plant_set(const ScatterSet& set) {
  planted_meshes.push_back(set.mesh);
  for (const ScatterDetail& detail : set.details) planted_meshes.push_back(detail.mesh);
  for (const ScatterLod& lod : set.lods) {
    planted_meshes.push_back(lod.mesh);
    for (const ScatterDetail& detail : lod.details) planted_meshes.push_back(detail.mesh);
  }
}

// The materials of the planted meshes uploaded so far (one uploaded later is planted then).
std::vector<bool> Renderer::Impl::planted_materials() const {
  std::vector<bool> planted(loaded_factors.size(), false);
  for (const int mesh : planted_meshes) {
    if (!is_index_of(mesh, meshes.size())) continue;
    for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(mesh)]) {
      if (is_index_of(part.material, planted.size())) planted[static_cast<std::size_t>(part.material)] = true;
    }
  }
  return planted;
}

void Renderer::Impl::refresh_material_factors() {
  std::vector<MaterialDesc> drawn = render_math::with_found_foliage(with_emission(loaded_factors, emission_overrides),
                                                                    planted_materials(), skinned_materials);
  if (render_math::foliage_changed(material_factors, drawn)) forget_kept_cascades();  // (they sway as drawn)
  material_factors = std::move(drawn);
  refresh_impostor_factors();  // (an impostor is lit as its mesh's leaves are)
}

std::size_t Renderer::Impl::lay_out_set(const ScatterSet& authored, std::size_t first) {
  ScatterSet thinned = render_math::thinned_set(authored, scatter_quality.density, scatter_quality.reach);
  ScatterSet set =
      render_math::strong_levels(render_math::opaque_details(std::move(thinned), see_through_meshes), mesh_triangles);
  add_cover_source(set);
  std::vector<int> own(set.lods.size() + 1, kNoLayout);
  const float scale = render_math::largest_scale(set);
  const int impostor = set.impostor.on() ? impostor_of(set.mesh, set.impostor) : kNoIndex;
  const ImpostorDesc sharp = sharp_impostor(set.impostor, impostor, scale, {set.visible_to, set.fade, laid_out_tan});
  set = render_math::impostor_moved_out(std::move(set), sharp.from);
  for (const render_math::DrawnLevel& level :
       render_math::drawn_levels(set, scale, laid_out_tan, scatter_quality.made_reach, impostor)) {
    first = lay_out_level(set, level, first, own);
  }
  return first;
}

// Whether a mesh is a blade field's: the card shapes blades from its vertices.
bool Renderer::Impl::blade_mesh(int mesh) const {
  const std::vector<GpuPrimitive>& parts = parts_of(mesh);
  return std::any_of(parts.begin(), parts.end(), [](const GpuPrimitive& part) { return part.blades != kNoIndex; });
}

std::vector<std::size_t> Renderer::Impl::triangle_counts() const {
  std::vector<std::size_t> counts;
  counts.reserve(meshes.size());
  for (const std::vector<GpuPrimitive>& parts : meshes) {
    std::size_t count = 0;
    for (const GpuPrimitive& part : parts) count += static_cast<std::size_t>(part.mesh.triangleCount);
    counts.push_back(count);
  }
  return counts;
}

bool Renderer::Impl::laid_out_as(std::uint64_t version, const render_detail::ScatterQuality& wanted) const {
  const auto fields = [](const render_detail::ScatterQuality& at) {
    return std::make_tuple(at.density, at.reach, at.made_reach, at.view_height);
  };
  return version == scatter_version && fields(wanted) == fields(scatter_quality);
}

// The first own level writes the set's records; every other level draws them over its own distances.
std::size_t Renderer::Impl::lay_out_level(const ScatterSet& set, const render_math::DrawnLevel& level,
                                          std::size_t first, std::vector<int>& own) {
  if (!drawable(level.mesh)) return first;
  if (level.made) {
    lay_out_made(level, own[level.source], set.fade);
    return first;
  }
  const int holder = records_holder(own);
  own[level.source] = static_cast<int>(scatter_layouts.size());
  if (holder == kNoLayout) return lay_out_records(set, level, first);
  lay_out_made(level, holder, set.fade);
  scatter_layouts.back().blades = blade_mesh(level.mesh);
  return first;
}

void Renderer::Impl::lay_out_made(const render_math::DrawnLevel& level, int source, float fade) {
  if (source == kNoLayout) return;
  const auto range = static_cast<int>(level_ranges.size());
  level_ranges.push_back(range_of(level.span, fade));
  // (A copy: the vector grows.)
  const render_math::ScatterLayout from = scatter_layouts[static_cast<std::size_t>(source)];
  scatter_layouts.push_back(made_layout(from, level, range));
}

std::size_t Renderer::Impl::lay_out_records(const ScatterSet& set, const render_math::DrawnLevel& level,
                                            std::size_t first) {
  std::vector<std::size_t> order;
  const Bounds bounds = render_math::levels_bounds(set, mesh_bounds);  // (the cells hold every own level)
  const ScatterLevel own{level.mesh, level.span.from, level.span.to};
  scatter_layouts.push_back(render_math::lay_out_level(set, own, bounds, first, order));
  scatter_layouts.back().switch_in = level.span.switch_in;
  scatter_layouts.back().switch_out = level.span.switch_out;
  scatter_layouts.back().blades = blade_mesh(level.mesh);
  return write_copies(set, level_look(set, level.span), first, order);
}

std::size_t Renderer::Impl::write_copies(const ScatterSet& set, render_math::InstanceLook look, std::size_t first,
                                         const std::vector<std::size_t>& order) {
  for (std::size_t at = 0; at < order.size(); ++at) {
    look.tint = copy_tint(set, order[at]);
    render_math::write_instance(texels, first + at, render_math::model_matrix(set.places[order[at]]), look);
  }
  return first + order.size();
}

void Renderer::Impl::send_level_scale(const Shader& program, const render_detail::LevelUniforms& levels, float bias) {
  render_detail::send(program, levels.scale, bias);
}

void Renderer::Impl::send_level_scale(bool depth_pass, float bias) {
  if (!depth_pass) return send_level_scale(shader, lit_uniforms.levels, bias);
  for (const render_detail::DepthProgram* program : depth_programs())
    send_level_scale(program->shader, program->uniforms.levels, bias);
}

const render_detail::LevelUniforms& Renderer::Impl::levels_of(const Shader& program) const {
  for (const render_detail::DepthProgram* caster : depth_programs()) {
    if (program.id == caster->shader.id) return caster->uniforms.levels;
  }
  if (program.id == motion_shader.id) return motion_uniforms.levels;
  return lit_uniforms.levels;
}

int Renderer::Impl::level_range_location(const Shader& program) const { return levels_of(program).range; }

void Renderer::Impl::use_mesh_shape(int mesh, const ObjectPass& pass) {
  use_mesh_sphere(mesh, pass);
  use_crown_box(mesh, pass);
}

// The box a mesh's leaves are shaded in by how deep they sit in it (only the lit pass lights them).
void Renderer::Impl::use_crown_box(int mesh, const ObjectPass& pass) {
  if (pass.meshes.shader.id != shader.id) return;
  const Bounds crown = crown_of(mesh);
  render_detail::send(shader, lit_uniforms.crown_middle, render_math::to_raylib(crown.center()));
  render_detail::send(shader, lit_uniforms.crown_reach, render_math::to_raylib(render_math::crown_reach(crown)));
}

// The box round a mesh's leaves (an impostor's: round the leaves of the mesh it pictures).
Bounds Renderer::Impl::crown_of(int mesh) const {
  if (render_math::is_impostor_mesh(mesh)) mesh = impostors[render_math::impostor_number(mesh)].mesh;
  return is_index_of(mesh, mesh_crowns.size()) ? mesh_crowns[static_cast<std::size_t>(mesh)] : Bounds{};
}

// The sphere a mesh's copies are sized by as they shrink out of sight (see send_size_angle).
void Renderer::Impl::use_mesh_sphere(int mesh, const ObjectPass& pass) {
  const Vector4 sphere = fading_sphere(mesh);
  render_detail::send(pass.meshes.shader, levels_of(pass.meshes.shader).mesh_sphere, sphere);
}

// The sphere around a mesh (an impostor's: around the mesh it pictures) in its own space, as the
// frame judges its size by (render_math::world_sphere): its middle, and its radius in w.
Vector4 Renderer::Impl::fading_sphere(int mesh) const {
  if (render_math::is_impostor_mesh(mesh)) {
    const render_math::ImpostorSphere& sphere = impostors[render_math::impostor_number(mesh)].sphere;
    return {sphere.center.x, sphere.center.y, sphere.center.z, sphere.radius};
  }
  if (!is_index_of(mesh, mesh_bounds.size())) return {0.0f, 0.0f, 0.0f, render_detail::kNoSizeFade};
  const Bounds& bounds = mesh_bounds[static_cast<std::size_t>(mesh)];
  const Vec3 middle = bounds.center();
  return {middle.x, middle.y, middle.z, render_math::half_diagonal(bounds)};
}

// The smallest a pass draws a copy at (View::min_angle; 0: copies do not fade by their size). The
// see-through and motion passes draw what the last lit pass gathered, so they take its angle.
void Renderer::Impl::send_size_angle(const Shader& program, float angle) {
  render_detail::send(program, levels_of(program).size_angle, angle);
}

void Renderer::Impl::use_level_range(int range, ObjectPass& pass) {
  if (range == pass.level_range) return;
  pass.level_range = range;
  static constexpr Vector4 kRecords{kOff, kOff, kOff, kOff};
  const bool own = !is_index_of(range, level_ranges.size());
  const Vector4 values = own ? kRecords : level_ranges[static_cast<std::size_t>(range)];
  render_detail::send(pass.meshes.shader, level_range_location(pass.meshes.shader), values);
}

void Renderer::Impl::gather_scattered(const render_math::View& view, bool depth_pass) {
  for (const render_math::ScatterLayout& layout : scatter_layouts) {
    if (set_seen(layout, view, depth_pass)) render_math::gather_set(batches, view, layout);
  }
}

}  // namespace redgem
