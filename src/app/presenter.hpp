#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/frame_budget.hpp"
#include "render/auto_exposure.hpp"
#include "render/material_emission.hpp"
#include "render/gpu_timers.hpp"
#include "render/hud.hpp"
#include "render/quality.hpp"
#include "render/window.hpp"
#include "scene/decals.hpp"
#include "scene/particles.hpp"
#include "scene/water_geometry.hpp"
#include "scene/water_ripples.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {
class DebugDrawBuffer;

// The number of the scene a game starts in; each scene it loads afterwards gets the next one.
inline constexpr int kFirstSceneGeneration = 0;

// Everything it takes to draw one frame of a game. The engine fills one per frame and hands it to
// its presenter; whatever a game can show is added here, once, and reaches every presenter.
// It is only good for the call it is given to: it points into the engine.
struct FrameView {
  const Scene& scene;
  // What the scene is made of (meshes, materials, textures), to be uploaded once per
  // `scene_generation`: the number goes up every time the game loads another scene.
  const SceneDesc& scene_desc;
  int scene_generation = 0;
  // What scripts drew over the game this frame (UI).
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const std::vector<HudItem>& hud;
  const ParticleSystem& particles;
  float motion_blur = 0.0f;  // Camera.motion_blur: 0 (none) to 1
  // What the game's camera changes of the scene's auto exposure (Camera.auto_exposure and the others).
  AutoExposureOverrides auto_exposure;
  // A touch screen's stick and buttons; none elsewhere.
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const std::vector<ControlCircle>& controls;
  // Where UI.image finds its pictures.
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const std::filesystem::path& images_dir;
  bool stop_recording = false;                         // a script ended the recording (Game.stop_recording)
  const WaterRippleSnapshot* water_ripples = nullptr;  // transient simulation state; drawing never ages it
  bool statistics_overlay = false;                     // replaces the developer window's basic FPS counter
  const DebugDrawBuffer* debug_draw = nullptr;         // frame-local world primitives, never scene objects
  // The scene's water as the simulation last found it: the camera under it looks underwater.
  const std::vector<WaterSurface>* water_surfaces = nullptr;
  // What scripts change of the materials' glow (Material.set_emission); none: the files' own.
  const EmissionOverrides* material_emission = nullptr;
  float backdrop_blur = 0.0f;           // Camera.backdrop_blur: 0 (none) to 1
  const DecalSystem* decals = nullptr;  // marks laid on the scene's surfaces (Decals)
  double seconds = 0.0;                 // of the game, as drawn: its waves are where its bodies float on them
};

// Who shows a game: a window of its own, a view inside another program, or nobody. The engine
// never opens a window or draws; it asks its presenter what it is drawn on and hands it each frame.
class Presenter {
 public:
  virtual ~Presenter() = default;
  // The size of what the game is drawn on, in pixels (what UI.width and UI.height say).
  virtual SurfaceSize surface_size() const = 0;
  // The size the world's picture is drawn at: the surface's, unless it is drawn at another size and
  // shown stretched over the surface (a render scale). Where the world's points are on the surface
  // follows from it (Camera.world_to_screen).
  virtual SurfaceSize picture_size() const { return surface_size(); }
  // Width in pixels of a text drawn over the game at that size (UI.text_width, text alignment).
  virtual int text_width(const std::string& text, int size) const = 0;
  virtual int font_text_width(const std::string& text, int size, const std::string&,
                              const std::filesystem::path&) const {
    return text_width(text, size);
  }
  // The game asks for the pointer to be hidden and kept (Input.mouse_locked), every frame; the
  // presenter decides whether it gets it.
  virtual void capture_cursor(bool wanted) = 0;
  // Draws one frame of the game and shows it.
  virtual void present(const FrameView& view) = 0;
  // Whether there is still somewhere to show the game: false ends Engine::run (a closed window).
  virtual bool open() const = 0;
  // How long the frame before this one took: what Engine::run advances the game by.
  virtual float frame_seconds() const = 0;
  // How long the graphics card took over the passes of a frame lately, measured while the
  // statistics overlay is shown; nothing measured by a presenter that does not draw, or cannot time.
  virtual GpuTimings gpu_timings() const { return {}; }
  // What the driver tells of the graphics card's memory, as a line for the statistics overlay
  // (see card_memory.hpp); empty from a presenter that does not draw, or a driver that tells nothing.
  virtual std::string card_memory() const { return {}; }
  // Readies what the scene the game is about to show under `generation` is drawn with (its
  // textures and meshes), a share a call, while the scene before it is still shown: about
  // `bytes` a call, within `budget`, at least one asset. True once it is all ready. One that does
  // not draw, or readies nothing ahead, is ready at once: the scene is uploaded when first shown.
  virtual bool prepare_scene(const SceneDesc& /*desc*/, int /*generation*/, std::size_t /*bytes*/,
                             const FrameBudget& /*budget*/) {
    return true;
  }
  // How much of what the scene of `generation` is drawn with prepare_scene has readied, 0 to 1.
  // All of it for one that readies nothing ahead.
  virtual float prepared_share(const SceneDesc& /*desc*/, int /*generation*/) const { return 1.0f; }
  // Drops what prepare_scene readied, for a scene that will not be shown after all.
  virtual void drop_prepared_scene() {}
  // Whether it draws the scene's pictures: the pictures of a scene read in the background are
  // decoded there for it, and prepare_scene has them on the graphics card once it says ready.
  virtual bool draws_pictures() const { return false; }
  // How many of the pictures of the scene of `generation` (its first ones) the graphics card holds
  // by now: the engine lets go of their files' bytes. None from a presenter that does not draw.
  virtual std::size_t pictures_on_card(int /*generation*/) const { return 0; }
  // The player's display settings (Settings in Ruby): the presenter takes what it can of them,
  // the ones the game starts with and each the game's scripts change. One that shows the game in
  // no window of its own takes no window's (the editor's view takes the quality; nobody, none).
  virtual void apply_display(const DisplaySettings& /*display*/) {}
  // The sizes the player may choose for the window, smallest first; none without a window.
  virtual std::vector<SurfaceSize> display_modes() const { return {}; }
  // The quality its graphics card draws at until the player chooses one (see device_quality.hpp);
  // none from a presenter that does not draw.
  virtual std::optional<QualityPreset> device_quality() const { return std::nullopt; }
};

// Nobody watches: a game played by a test or on a server. It has the size it was given, texts
// are as wide as a usual letter makes them, and every frame counts as one fixed step.
class NullPresenter final : public Presenter {
 public:
  // `frame_seconds`: what every frame counts as, the game's fixed step.
  explicit NullPresenter(SurfaceSize size, float frame_seconds = config::kDefaultFixedDeltaSeconds)
      : size_(size), frame_seconds_(frame_seconds) {}
  SurfaceSize surface_size() const override { return size_; }
  int text_width(const std::string& text, int size) const override;
  void capture_cursor(bool) override {}
  void present(const FrameView&) override {}
  bool open() const override { return true; }
  float frame_seconds() const override { return frame_seconds_; }

 private:
  SurfaceSize size_;
  float frame_seconds_;
};

}  // namespace redgem
