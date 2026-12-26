#pragma once

// A window and a renderer for scenes made in code, and what they drew, as pixels a test can read.

#include <raylib.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "render/renderer.hpp"
#include "render/window.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/shapes/primitives.hpp"

namespace redgem::test {

// Time a test gives staging: it is cut short by the bytes it is given, never by the clock.
inline constexpr double kStageSeconds = 3600.0;

// A picture the renderer drew.
struct Picture {
  int width = 0;
  int height = 0;
  std::vector<::Color> pixels;  // row by row

  // Where the pixels `wanted` picks are, on average, across the picture (0 at its left, 1 at its
  // right), and how many there are.
  struct Found {
    float across = 0.0f;
    std::size_t count = 0;
  };
  Found find(const std::function<bool(::Color)>& wanted) const;
  ::Color at(float across, float down) const;
};

class RenderStage {
 public:
  RenderStage();
  // A picture `width` by `height` pixels instead of the usual square one.
  RenderStage(int width, int height);
  ~RenderStage();
  RenderStage(const RenderStage&) = delete;
  RenderStage& operator=(const RenderStage&) = delete;

  // Uploads a scene's meshes and materials, replacing the last one's.
  void set_clock(double seconds) { renderer_->set_clock(seconds); }
  void set_water_clock(double seconds) { renderer_->set_water_clock(seconds); }
  void upload(const SceneDesc& desc) { renderer_->upload(desc); }
  void set_underwater(const UnderwaterView& view) { renderer_->set_underwater(view); }
  // What the next draws allow (ultra's, everything, until set).
  void set_quality(const QualityCaps& caps) { renderer_->set_quality(caps); }
  // Brings the uploaded scene up to date with what changed in `desc` since, as the editor does
  // every frame (new pictures and materials, and their values).
  void sync(const SceneDesc& desc) { renderer_->sync(desc); }
  // Sends the terrains' weights a script painted since (what a running game does every frame).
  void follow_terrain_weights(const SceneDesc& desc) { renderer_->follow_terrain_weights(desc); }
  // Readies the next scene's assets ahead of its upload, about `bytes` a call (Renderer::stage).
  bool stage(const SceneDesc& desc, int scene, std::size_t bytes) {
    return renderer_->stage(desc, scene, bytes, FrameBudget({}, kStageSeconds));
  }
  void upload(const SceneDesc& desc, int scene) { renderer_->upload(desc, scene); }
  void drop_staged() { renderer_->drop_staged(); }
  // What the frames drawn since timing went on cost, pass by pass (Renderer::gpu_timings).
  void set_gpu_timing(bool on) { renderer_->set_gpu_timing(on); }
  // Whether the motion pass draws where things moved from, not the lit pass (Renderer::draw_motion_apart).
  void draw_motion_apart(bool apart) { renderer_->draw_motion_apart(apart); }
  GpuTimings gpu_timings() const { return renderer_->gpu_timings(); }
  void begin_scene_texture_use() { renderer_->begin_scene_texture_use(); }
  void end_scene_texture_use() { renderer_->end_scene_texture_use(); }
  Texture2D scene_texture(int image) const { return renderer_->scene_texture(image); }
  std::size_t scene_texture_count() const { return renderer_->scene_texture_count(); }
  // Where the scene's pictures (a sky picture) and its particles' are looked for.
  void set_images_dir(const std::filesystem::path& dir) { renderer_->set_images_dir(dir); }
  // The decals the next draws show; null for none.
  void set_decals(const DecalSystem* decals) { renderer_->set_decals(decals); }
  // The scene as its camera sees it, with `particles` when given; also written to
  // <screenshots>/render/<name>.png for whoever looks at the run afterwards.
  Picture draw(const Scene& scene, const std::string& name, const ParticleSystem* particles = nullptr,
               const WaterRippleSnapshot* water_ripples = nullptr);

  // Unjittered debug test scenes with depth and x-ray commands over their opaque objects.
  Picture draw_debug(const Scene& scene, const DebugDrawBuffer& commands, const std::string& name);
  // Default-screen readback before EndDrawing flushes: draw_world must finish its native quad.
  Picture draw_debug_native(const Scene& scene, const DebugDrawBuffer& commands, const std::string& name);
  // Flat UI drawn into the same target, for testing images and text.
  Picture draw_hud(const std::vector<HudItem>& hud, const std::string& name);

 private:
  Picture capture(const std::string& name);
  Window window_;
  std::unique_ptr<Renderer> renderer_;
  RenderTexture2D target_{};
};

// A camera node at `position`, looking at the origin.
NodeDesc camera_at(Vec3 position);
// A cube a meter across, drawn with `material`.
MeshDesc cube_mesh(int material);
// A primitive shape a meter across (a cube, a ball...), drawn with `material`.
MeshDesc shape_mesh(PrimitiveShape shape, int material);
// A one-texel PNG picture of `color`, as a scene's image.
ImageData solid_picture(::Color color);
// A material that shines with its own color, `glow` times over: lit the same whatever the light.
MaterialDesc glowing_material(Color color, float glow);

}  // namespace redgem::test
