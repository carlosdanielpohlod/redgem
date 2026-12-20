#include "render/renderer.hpp"

#include <raylib.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "core/config.hpp"
#include "render/mesh_pieces.hpp"
#include "render/morph_shapes.hpp"
#include "render/debug_draw.hpp"
#include "render/render_config.hpp"
#include "render/renderer_impl.hpp"
#include "render/gpu_tier.hpp"
#include "scene/scene_config.hpp"

namespace redgem {
namespace {

using render_detail::GpuPrimitive;

constexpr float kNoMotionBlur = 0.0f;
constexpr float kFullMotionBlur = 1.0f;
// raylib's vertex buffer slots for a mesh's positions and normals.
constexpr int kPositionBuffer = 0;
constexpr int kNormalBuffer = 2;
constexpr int kColorBuffer = 3;
constexpr int kTangentBuffer = 4;

void update_vertex_colors(const Mesh& mesh, const PrimitiveDesc& primitive) {
  const auto count = vertex_count_of(primitive) * config::kChannelsPerColor;
  const std::vector<std::uint8_t> white(primitive.colors.empty() ? count : 0, config::kMaxColorByte);
  const auto& colors = primitive.colors.empty() ? white : primitive.colors;
  UpdateMeshBuffer(mesh, kColorBuffer, colors.data(), static_cast<int>(colors.size()), 0);
}

// Same vertices in the same order, only moved: write over the buffers already on the card.
void move_vertices(const Mesh& mesh, const PrimitiveDesc& primitive) {
  if (static_cast<int>(vertex_count_of(primitive)) != mesh.vertexCount) return;
  const int bytes = static_cast<int>(primitive.positions.size() * sizeof(float));
  UpdateMeshBuffer(mesh, kPositionBuffer, primitive.positions.data(), bytes, 0);
  UpdateMeshBuffer(mesh, kNormalBuffer, primitive.normals.data(), bytes, 0);
  if (vertex_data_of(primitive).tangents && mesh.vboId[kTangentBuffer] != 0) {
    const int tangent_bytes = static_cast<int>(primitive.tangents.size() * sizeof(float));
    UpdateMeshBuffer(mesh, kTangentBuffer, primitive.tangents.data(), tangent_bytes, 0);
  }
  update_vertex_colors(mesh, primitive);
}

// Each part of a refreshed mesh gets the piece it was made from, moved to where it is now.
void refresh_mesh_parts(std::vector<GpuPrimitive>& parts, const std::vector<PrimitiveDesc>& pieces) {
  for (GpuPrimitive& part : parts) {
    if (part.piece >= pieces.size()) continue;
    move_vertices(part.mesh, pieces[part.piece]);
    part.sphere = render_math::piece_sphere(pieces[part.piece]);
  }
}

// A minimized window has no size: there is nothing to draw into.
bool has_area(int width, int height) { return width > 0 && height > 0; }

// The serial of the camera object the scene is seen through (kNoSerial without one): when it
// changes, the frames before show another place.
std::uint64_t viewer_of(const Scene& scene) {
  const ObjectId camera = scene.main_camera();
  return camera == kNoObject ? kNoSerial : scene.at(camera).serial;
}

}  // namespace

Renderer::Renderer(const Window&) : impl_(std::make_unique<Impl>()) {
  render_detail::find_gpu_tier();
  impl_->load_pipeline();
  impl_->load_ui_font();
}

Renderer::~Renderer() {
  end_scene_texture_use();
  impl_->release_staged();  // (assets readied for a scene never shown)
  impl_->release();
}

void Renderer::upload(const SceneDesc& desc) { upload(desc, kNoStagedScene); }

void Renderer::upload(const SceneDesc& desc, int scene) {
  if (impl_->staged.scene != scene) impl_->release_staged();
  impl_->release_assets();
  impl_->reset_water_ripples();
  impl_->faces_captured = 0;  // do not reflect the previous scene while the new one is captured
  impl_->frames_since_face = 0;
  ++impl_->scene_uploads;         // nor mix its frames into the new one's
  impl_->forget_kept_cascades();  // nor keep its far shadows
  impl_->forget_sky_views();      // nor the sky it covered
  impl_->caster_states.clear();
  impl_->adopt_staged(desc);
  sync(desc);
}

namespace {
// Whether a frame's share of staging is used: its bytes sent, or its time gone.
bool share_used(std::size_t sent, std::size_t bytes, const FrameBudget& budget) {
  return sent >= bytes || budget.spent();
}
}  // namespace

bool Renderer::stage(const SceneDesc& desc, int scene, std::size_t bytes, const FrameBudget& budget) {
  if (impl_->staged.scene != scene) impl_->release_staged();
  impl_->staged.scene = scene;
  std::size_t sent = 0;
  while (!impl_->staged_all(desc)) {
    sent += impl_->stage_next(desc);  // (one at least, whatever is left of the frame)
    if (share_used(sent, bytes, budget)) break;
  }
  return impl_->staged_all(desc);
}

void Renderer::drop_staged() { impl_->release_staged(); }

float Renderer::staged_share(const SceneDesc& desc, int scene) const {
  const auto& staged = impl_->staged;
  if (staged.scene != scene) return 0.0f;
  const std::size_t ready = staged.textures.size() + staged.meshes.size();
  const std::size_t total = desc.images.size() + desc.meshes.size();
  return total == 0 ? 1.0f : std::min(1.0f, static_cast<float>(ready) / static_cast<float>(total));
}

void Renderer::sync(const SceneDesc& desc) {
  impl_->upload_new_textures(desc);
  impl_->upload_new_materials(desc);
  impl_->refresh_material_values(desc);
  impl_->upload_new_meshes(desc);
  impl_->sync_terrains(desc);
  impl_->note_see_through_meshes();
}

void Renderer::follow_terrain_weights(const SceneDesc& desc) { impl_->follow_terrain_weights(desc); }

bool Renderer::holds_part_of(const SceneDesc& desc) const {
  return impl_->textures.size() <= desc.images.size() && impl_->materials.size() <= desc.materials.size() &&
         impl_->meshes.size() <= desc.meshes.size();
}

bool Renderer::Impl::lacks_some_of(const SceneDesc& desc) const {
  return textures.size() < desc.images.size() || materials.size() < desc.materials.size() ||
         meshes.size() < desc.meshes.size();
}

bool Renderer::follow_new_assets(const SceneDesc& desc) {
  impl_->release_emptied_blade_meshes(desc);
  if (!impl_->lacks_some_of(desc)) return false;
  impl_->upload_new_textures(desc);                       // (a spawned prefab's pictures)
  if (desc.materials.size() > impl_->materials.size()) {  // (River.new's and Waterfall.new's water)
    impl_->upload_new_materials(desc);
    impl_->refresh_material_values(desc);
  }
  impl_->upload_new_meshes(desc);
  impl_->note_see_through_meshes();
  return true;
}

void Renderer::refresh_mesh(const SceneDesc& desc, int mesh) {
  const bool uploaded = is_index_of(mesh, impl_->meshes.size()) && is_index_of(mesh, desc.meshes.size());
  if (!uploaded) return;
  const auto index = static_cast<std::size_t>(mesh);
  impl_->forget_kept_cascades();                    // (they hold its old shape)
  render_math::redraw_sky_views(impl_->sky_views);  // (so do they, until each is drawn again)
  const MeshDesc& source = desc.meshes[index];
  // The mesh is cut as it was when it was uploaded: each part gets the piece it was made from.
  const std::vector<PrimitiveDesc> pieces = mesh_pieces(source, config::kMaxVerticesPerMesh);
  refresh_mesh_parts(impl_->meshes[index], pieces);
  impl_->refresh_mesh_boxes(source, desc.materials, index);
  impl_->rebake_impostors(static_cast<int>(index));  // (its far copies show it as it is now)
}

Camera3D Renderer::scene_camera(const Scene& scene) const { return impl_->camera_for(scene); }

void Renderer::draw_plain(const Scene& scene, const Camera3D& camera, const RenderTexture2D* output,
                          const ParticleSystem* particles, const WaterRippleSnapshot* water_ripples) {
  const int width = output != nullptr ? output->texture.width : GetRenderWidth();
  const int height = output != nullptr ? output->texture.height : GetRenderHeight();
  if (!has_area(width, height)) return;
  Impl::use_far_plane(scene);
  impl_->prepare_water_ripples(scene, water_ripples);
  Environment env = within_quality(scene_environment(scene), impl_->quality, impl_->gpu);
  env.auto_exposure = with_overrides(env.auto_exposure, impl_->exposure_overrides);
  impl_->ensure_frame_targets({width, height}, env);
  impl_->temporal.viewer = viewer_of(scene);
  const float aspect = static_cast<float>(width) / static_cast<float>(height);
  impl_->draw_timed_passes(scene, camera, env, aspect, particles, output);
  impl_->end_temporal();
  impl_->previous_water_ripples = impl_->water_ripples;
}

void Renderer::set_gpu_timing(bool on) { impl_->gpu_timers.set_enabled(on); }

GpuTimings Renderer::gpu_timings() const { return impl_->gpu_timers.timings(); }

void Renderer::set_motion_blur(float amount) {
  impl_->motion_blur = std::clamp(amount, kNoMotionBlur, kFullMotionBlur);
}

void Renderer::set_backdrop_blur(float amount) {
  impl_->backdrop_blur = std::clamp(amount, kNoMotionBlur, kFullMotionBlur);
}

void Renderer::set_auto_exposure(const AutoExposureOverrides& overrides) { impl_->exposure_overrides = overrides; }
void Renderer::set_decals(const DecalSystem* decals) { impl_->decals = decals; }

void Renderer::set_material_emission(const EmissionOverrides& overrides) {
  if (same_emission(overrides, impl_->emission_overrides)) return;
  impl_->emission_overrides = overrides;
  impl_->refresh_material_factors();
}

void Renderer::set_underwater(const UnderwaterView& view) { impl_->underwater = view; }

void Renderer::set_quality(const QualityCaps& caps) { impl_->quality = caps; }

const QualityCaps& Renderer::quality() const { return impl_->quality; }

void Renderer::allow_temporal_antialias(bool allowed) { impl_->temporal_allowed = allowed; }

void Renderer::draw_motion_apart(bool apart) { impl_->motion_apart = apart; }

void Renderer::set_clock(std::optional<double> seconds) { impl_->clock = seconds; }
void Renderer::set_water_clock(std::optional<double> seconds) { impl_->water_clock = seconds; }

void Renderer::set_images_dir(const std::filesystem::path& dir) {
  impl_->release_ui_images();
  impl_->drop_cached_skies();  // kept skies were another folder's pictures
  impl_->images_dir = dir;
  impl_->ui_fonts.set_directory(dir.parent_path() / config::kFontsDirName);
}

void Renderer::set_show_prefabs(bool show) { impl_->show_prefabs = show; }
void Renderer::draw_view_models_apart(bool apart) { impl_->view_models_apart = apart; }

}  // namespace redgem
