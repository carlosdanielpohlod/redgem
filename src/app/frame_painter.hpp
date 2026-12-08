#pragma once

#include <cstddef>
#include <filesystem>

#include "app/presenter.hpp"
#include "render/renderer.hpp"

namespace redgem {

// Draws a game's frames with a renderer: the one way a FrameView becomes a picture, shared by
// every presenter that draws (the game's own window, the editor's Scene view).
class FramePainter {
 public:
  // `renderer` has to outlive the painter.
  explicit FramePainter(Renderer& renderer) : renderer_(renderer) {}

  // Draws the frame into `output`, or onto the screen when null (then between the window's
  // begin_frame and end_frame). The scene's meshes, materials and textures are uploaded first
  // when the game changed scene since the last frame painted.
  void paint(const FrameView& view, const RenderTexture2D* output = nullptr);
  // The two halves of paint, for a picture whose world is drawn at another size than what is flat
  // over it (see DisplaySettings::render_scale): the world, then the interface and touch controls.
  void paint_world(const FrameView& view, const RenderTexture2D* output);
  void paint_flat(const FrameView& view, const RenderTexture2D* output = nullptr);
  // Readies the assets of the scene the game will show under `generation` (see
  // Presenter::prepare_scene); what it readied for another generation is dropped first.
  bool prepare(const SceneDesc& desc, int generation, std::size_t bytes, const FrameBudget& budget);
  // How much of it prepare has readied, 0 to 1 (see Presenter::prepared_share).
  float prepared_share(const SceneDesc& desc, int generation) const { return renderer_.staged_share(desc, generation); }
  void drop_prepared();
  // Says the renderer already holds the assets of this generation of the game's scene (the editor
  // plays the scene it was drawing): they are not uploaded again.
  void assume_uploaded(int scene_generation) { uploaded_generation_ = scene_generation; }
  // The generation of the game's scene whose assets the renderer holds; kNothingUploaded before any.
  int uploaded_generation() const { return uploaded_generation_; }
  // How many of the pictures of the scene of `generation` the renderer holds (see
  // Presenter::pictures_on_card): none of a generation it was not given.
  std::size_t pictures_on_card(int generation) const;
  // Whether the renderer took assets the game added to its scene (a spawned prefab's, Grass.field's)
  // since the painter was made.
  bool took_added_assets() const { return took_added_assets_; }

  static constexpr int kNothingUploaded = -1;

 private:
  void follow_game(const FrameView& view);
  // Uploads the scene of a generation it has not drawn yet, taking what was readied for it.
  void take_scene(const FrameView& view);
  void follow_added_assets(const FrameView& view);
  static UnderwaterView underwater_of(const FrameView& view, const Camera3D& camera);

  Renderer& renderer_;
  int uploaded_generation_ = kNothingUploaded;
  bool took_added_assets_ = false;
  std::filesystem::path images_dir_;
};

}  // namespace redgem
