#pragma once

#include <raylib.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/frame_budget.hpp"
#include "render/auto_exposure.hpp"
#include "render/material_emission.hpp"
#include "render/gpu_timers.hpp"
#include "render/hud.hpp"
#include "render/quality.hpp"
#include "render/underwater.hpp"
#include "scene/decals.hpp"
#include "scene/particles.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/water_ripples.hpp"

namespace redgem {

class Window;
class DebugDrawBuffer;

// Owns every GPU resource a game is drawn with (shaders, targets, meshes, textures, fonts,
// pictures) and draws with them. It draws in whatever window is open: that window is somebody
// else's, and has to outlive the renderer. Only one instance may exist at a time.
class Renderer {
 public:
  // `window` is the open window it draws in: asked for so that there is one.
  explicit Renderer(const Window& window);
  ~Renderer();
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  // Uploads meshes, materials and textures, replacing the previous scene's assets. What was staged
  // is dropped.
  void upload(const SceneDesc& desc);
  // The same for the scene staged under `scene` (see stage): its staged assets are taken instead of
  // being sent again; what was staged under another is dropped.
  void upload(const SceneDesc& desc, int scene);
  // Uploads assets added to `desc` since the last upload/sync and refreshes every material's values
  // (cheap enough to call every frame in the editor).
  void sync(const SceneDesc& desc);
  // Readies the textures and meshes of the scene to be shown next on the graphics card, a share at
  // a time, while the scene uploaded before is still drawn: about `bytes` a call, within
  // `budget`, at least one asset. `scene` is what the caller calls that scene (a generation): what
  // was staged under another is dropped first. True once all of them are.
  bool stage(const SceneDesc& desc, int scene, std::size_t bytes, const FrameBudget& budget);
  static constexpr int kNoStagedScene = -1;  // (what stage is never called with)
  // How much of the scene staged under `scene` is ready, 0 to 1: none of one not staged.
  float staged_share(const SceneDesc& desc, int scene) const;
  // Releases what stage readied (a scene that will not be shown after all).
  void drop_staged();
  // Borrows an uploaded image for this frame, or returns an empty texture. Never unload it.
  Texture2D scene_texture(int image) const;
  // How many of the scene's first pictures have been dealt with: on the card, or left off it as a
  // fallback nothing shows (its texture shows its KTX2 picture instead).
  std::size_t scene_texture_count() const;
  std::uint64_t scene_upload_count() const;
  // Keep replaced scene textures alive until queued UI draws have finished.
  void begin_scene_texture_use();
  void end_scene_texture_use();
  // Uploads again the vertices of a mesh that was reshaped (a sculpted terrain).
  void refresh_mesh(const SceneDesc& desc, int mesh);
  // Sends the weights of the terrains' ground layers that changed since they were sent (a script
  // painted them): cheap enough to call every frame.
  void follow_terrain_weights(const SceneDesc& desc);
  // Puts on the card the meshes a script added to the running scene since (Grass.field's blades,
  // River.new's water, a spawned prefab's), and the pictures and materials added with them: cheap
  // enough to call every frame. Says whether there were any.
  bool follow_new_assets(const SceneDesc& desc);
  // Whether every asset on the card is one of `desc`'s, at its place: then what `desc` added since
  // can follow (follow_new_assets). Not so when the renderer holds more than `desc` has.
  bool holds_part_of(const SceneDesc& desc) const;
  // Camera of the scene's main camera object (or a default one).
  Camera3D scene_camera(const Scene& scene) const;
  // Draws the scene with its environment (sky, fog) and post-processing (bloom, tone mapping,
  // vignette, anti-aliasing), without HUD, into `output` or onto the screen when null. Must not
  // be called between BeginTextureMode/EndTextureMode. The scene's depth is copied to `output`,
  // so overlays drawn into it afterwards are hidden behind objects.
  // `particles`, when given, are drawn over the objects (and behind the ones in front of them).
  void draw_world(const Scene& scene, const Camera3D& camera, const RenderTexture2D* output = nullptr,
                  const ParticleSystem* particles = nullptr, const WaterRippleSnapshot* water_ripples = nullptr,
                  const DebugDrawBuffer* debug = nullptr);
  // Overlays commands on a target whose color/depth draw_world just filled with this camera.
  // Caller supplies an unjittered world frame and matching clip planes; no default-screen depth
  // is assumed. Ends in the normal 2D state, ready for HUD, without writing scene depth.
  void draw_debug(const DebugDrawBuffer& commands, const Camera3D& camera, const RenderTexture2D& output);
  // Draws what scripts put on screen this frame: texts, rectangles and images.
  void draw_hud(const std::vector<HudItem>& hud);
  // Whether the card's time over each pass of a frame is measured (while the statistics overlay
  // shows it), and the last it measured: nothing where the card cannot time (see gpu_timers.hpp).
  void set_gpu_timing(bool on);
  GpuTimings gpu_timings() const;
  // How much the picture streaks with speed, 0 (none) to 1 (see Camera.motion_blur in Ruby).
  void set_motion_blur(float amount);
  // How much the whole picture is blurred, 0 (none) to 1 (see Camera.backdrop_blur in Ruby).
  void set_backdrop_blur(float amount);
  // What the game's camera changes of the scene's auto exposure (see Camera.auto_exposure in Ruby):
  // what it leaves empty follows the scene's environment.
  void set_auto_exposure(const AutoExposureOverrides& overrides);
  // What scripts change of the materials' glow, by name (Material.set_emission in Ruby): every
  // material of a name it holds glows with its light instead of the file's.
  void set_material_emission(const EmissionOverrides& overrides);
  // Where the camera of the next frames is against the water: under it, they look underwater.
  void set_underwater(const UnderwaterView& view);
  // The most the scene's environment and its scattered copies get of what they ask for (the
  // player's quality); everything unless said.
  void set_quality(const QualityCaps& caps);
  const QualityCaps& quality() const;
  // Whether environments that ask for temporal anti-aliasing get it (on unless said): a view whose
  // overlays are drawn with the camera unjittered afterwards (the editor's) does without.
  void allow_temporal_antialias(bool allowed);
  // Whether where the opaque surfaces moved from (for temporal anti-aliasing) is drawn by a pass of
  // its own after the lit pass, as on cards without textures of several samples a pixel (OpenGL ES),
  // instead of by the lit pass itself (off unless said): to compare the two ways on any card.
  void draw_motion_apart(bool apart);
  // The clock what moves with time (wind, film grain) follows, in seconds; nothing for the real
  // one. A recording sets it to the game's, which advances a fixed step every frame.
  void set_clock(std::optional<double> seconds);
  // The clock the water's waves follow: a running game's, so that they are drawn where its bodies
  // float on them, and stand still while it is paused; nothing for the one above.
  void set_water_clock(std::optional<double> seconds);
  // Where UI.image looks for pictures (the game's images/ folder).
  void set_images_dir(const std::filesystem::path& dir);
  // Width in pixels of a text drawn by draw_hud at that size.
  int text_width(const std::string& text, int size) const;
  int font_text_width(const std::string& text, int size, const std::string& font,
                      const std::filesystem::path& folder) const;
  // Prefabs (spawn templates) are hidden in games and shown in the editor.
  void set_show_prefabs(bool show);
  // View model objects (a first-person weapon) are drawn apart, over the world, with their own
  // field of view in a game; the editor's view, from a camera of its own, draws them where they are.
  void draw_view_models_apart(bool apart);
  // The marks laid on the scene's surfaces (Decals), drawn by draw_world while it is given; null
  // for none. What it points to must outlast the draws it is given for.
  void set_decals(const DecalSystem* decals);
  // Draws a touch screen's controls over everything: see-through, brighter where a finger is.
  void draw_controls(const std::vector<ControlCircle>& controls);

 private:
  void draw_plain(const Scene& scene, const Camera3D& camera, const RenderTexture2D* output,
                  const ParticleSystem* particles, const WaterRippleSnapshot* water_ripples);
  void draw_debug_world(const Scene& scene, const Camera3D& camera, const RenderTexture2D* output,
                        const ParticleSystem* particles, const WaterRippleSnapshot* water_ripples,
                        const DebugDrawBuffer& commands);
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace redgem
