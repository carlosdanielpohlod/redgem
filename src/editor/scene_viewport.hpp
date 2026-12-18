#pragma once

#include <raylib.h>

#include <string>
#include <utility>
#include <vector>

#include "app/frame_painter.hpp"
#include "app/presenter.hpp"
#include "render/debug_draw.hpp"
#include "editor/gated_input_source.hpp"

namespace redgem {
class Engine;

class Renderer;
class Window;

// The Scene view's picture: a texture as big as the view that the scene is drawn into, where the
// view is on screen, and the camera it is seen through.
struct SceneViewport {
  RenderTexture2D target{};
  int width = 0;
  int height = 0;
  float screen_x = 0.0f;
  float screen_y = 0.0f;
  bool hovered = false;
  bool focused = false;
  Camera3D camera{};

  ~SceneViewport();
  SceneViewport() = default;
  SceneViewport(const SceneViewport&) = delete;
  SceneViewport& operator=(const SceneViewport&) = delete;

  // A texture of this size (never smaller than a few pixels), kept when it already is.
  void resize(int w, int h);
  float width_pixels() const { return static_cast<float>(width); }
  float height_pixels() const { return static_cast<float>(height); }
  // The mouse in the view's own pixels.
  Vector2 mouse() const;
  // The ray into the scene through a point of the view.
  Ray ray_at(float x, float y) const;

 private:
  bool already(int w, int h) const { return w == width && h == height && target.id != 0; }
};

// Shows the running game in the Scene view, as a window of its own would: the view is the
// game's screen, drawn with the editor's renderer into the view's picture, at the game's quality
// (the card's own unless the game or its scripts name one) and with its smoothed edges.
class GameView final : public Presenter {
 public:
  // `card_quality`: what the game is drawn at until it or its game.json names a quality.
  GameView(Window& window, Renderer& renderer, SceneViewport& view, const GatedInputSource& input,
           QualityPreset card_quality, bool scene_assets_uploaded = true);

  SurfaceSize surface_size() const override { return {view_.width, view_.height}; }
  int text_width(const std::string& text, int size) const override;
  int font_text_width(const std::string& text, int size, const std::string& font,
                      const std::filesystem::path& folder) const override;
  // A game that locks the pointer gets it while it has the focus; Esc (Stop) gives it back.
  void capture_cursor(bool wanted) override;
  void present(const FrameView& view) override;
  // The quality of what the game shows; the window's own settings are the editor's business.
  void apply_display(const DisplaySettings& display) override;
  std::optional<QualityPreset> device_quality() const override { return device_quality_; }
  void set_physics_debug(Engine* engine) { physics_debug_engine_ = engine; }
  // Lines the editor adds to the game's debug pass (the selection's NPC gizmos), until replaced.
  void set_gizmo_lines(std::vector<DebugDrawItem> lines) { gizmo_lines_ = std::move(lines); }
  bool physics_debug_truncated() const { return physics_debug_truncated_; }
  // Whether the view shows a picture the game drew at its size now, through the view's camera.
  bool picture_fits_view() const { return presented_width_ == view_.width && presented_height_ == view_.height; }
  // The view is there for as long as the editor is: closing the window is the editor's business.
  bool open() const override { return true; }
  float frame_seconds() const override;
  std::size_t pictures_on_card(int generation) const override { return painter_.pictures_on_card(generation); }

  // Whether runtime loading replaced the edited scene's assets, or added some to them.
  bool switched_scene() const {
    return initial_assets_changed_ || painter_.uploaded_generation() != kFirstSceneGeneration ||
           painter_.took_added_assets();
  }

 private:
  void paint_with_debug(const FrameView& view);
  FrameView debug_view(const FrameView& view);
  bool adds_debug() const { return physics_debug_engine_ != nullptr || !gizmo_lines_.empty(); }
  Engine* physics_debug_engine_ = nullptr;
  std::vector<DebugDrawItem> gizmo_lines_;
  DebugDrawBuffer physics_commands_;
  bool physics_debug_truncated_ = false;
  int presented_width_ = 0;  // the size of the game's last picture (none drawn yet)
  int presented_height_ = 0;
  bool pointer_granted(bool wanted) const { return input_.enabled && wanted; }

  Window& window_;
  Renderer& renderer_;
  SceneViewport& view_;
  const GatedInputSource& input_;
  FramePainter painter_;
  QualityPreset device_quality_;
  bool initial_assets_changed_ = false;
};

}  // namespace redgem
