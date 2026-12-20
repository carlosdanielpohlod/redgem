#include "app/frame_painter.hpp"

#include <optional>

#include "app/scene_water.hpp"
#include "render/frame_hitches.hpp"
#include "render/render_math.hpp"

namespace redgem {

bool FramePainter::prepare(const SceneDesc& desc, int generation, std::size_t bytes, const FrameBudget& budget) {
  count_frame_event(FrameEvent::Streaming);
  return renderer_.stage(desc, generation, bytes, budget);
}

void FramePainter::drop_prepared() { renderer_.drop_staged(); }

void FramePainter::take_scene(const FrameView& view) {
  count_frame_event(FrameEvent::Streaming);
  renderer_.upload(view.scene_desc, view.scene_generation);  // (with what was readied for it)
  uploaded_generation_ = view.scene_generation;
}

void FramePainter::follow_game(const FrameView& view) {
  if (view.scene_generation != uploaded_generation_) take_scene(view);
  // (Naming the folder again would drop the pictures already loaded from it.)
  if (view.images_dir != images_dir_) {
    images_dir_ = view.images_dir;
    renderer_.set_images_dir(images_dir_);
  }
  renderer_.set_motion_blur(view.motion_blur);
  renderer_.set_backdrop_blur(view.backdrop_blur);
  renderer_.set_auto_exposure(view.auto_exposure);
  if (view.material_emission != nullptr) renderer_.set_material_emission(*view.material_emission);
  renderer_.follow_terrain_weights(view.scene_desc);  // (Terrain.paint_by_rules)
  follow_added_assets(view);
}

// Scene.spawn_prefab, Grass.field: the scene's own assets are not sent again, unless the renderer
// holds others than the game's (the editor's, from before the game started).
void FramePainter::follow_added_assets(const FrameView& view) {
  if (!renderer_.holds_part_of(view.scene_desc)) {
    take_scene(view);
    took_added_assets_ = true;
    return;
  }
  if (renderer_.follow_new_assets(view.scene_desc)) took_added_assets_ = true;
}

std::size_t FramePainter::pictures_on_card(int generation) const {
  return generation == uploaded_generation_ ? renderer_.scene_texture_count() : 0;
}

void FramePainter::paint(const FrameView& view, const RenderTexture2D* output) {
  paint_world(view, output);
  paint_flat(view, output);
}

void FramePainter::paint_world(const FrameView& view, const RenderTexture2D* output) {
  follow_game(view);
  const Camera3D camera = renderer_.scene_camera(view.scene);
  renderer_.set_underwater(underwater_of(view, camera));
  renderer_.set_decals(view.decals);  // (only while it draws: the frame view points into the engine)
  renderer_.set_water_clock(view.seconds);
  renderer_.draw_world(view.scene, camera, output, &view.particles, view.water_ripples, view.debug_draw);
  renderer_.set_water_clock(std::nullopt);
  renderer_.set_decals(nullptr);
}

UnderwaterView FramePainter::underwater_of(const FrameView& view, const Camera3D& camera) {
  if (view.water_surfaces == nullptr) return {};
  return underwater_view(*view.water_surfaces, render_math::to_vec3(camera.position), view.seconds);
}

// What is flat goes over the finished picture: the game's interface, then a touch screen's controls.
void FramePainter::paint_flat(const FrameView& view, const RenderTexture2D* output) {
  if (output != nullptr) BeginTextureMode(*output);
  renderer_.draw_hud(view.hud);
  renderer_.draw_controls(view.controls);
  if (output != nullptr) EndTextureMode();
}

}  // namespace redgem
