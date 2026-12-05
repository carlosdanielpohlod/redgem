#pragma once

// The compute tier's occlusion culling (render/gpu_tier.hpp), on the graphics card, of the
// camera's scattered copies, in two phases a frame and with nothing read back:
//   1. the copies seen the frame before are kept (list 0), and their depth is drawn with the rest
//      of the pass's;
//   2. a pyramid of the farthest depth so far is built, and every copy is tested against it: the
//      ones seen go to list 1, which is shaded, and the ones seen now and not before to list 2,
//      whose depth is drawn before the shading. Whether each was seen is kept for the next frame.
// A copy that comes into view is drawn the frame it does: none is a frame late. The card counts
// what each list draws itself (indirect draws). Desktop OpenGL 4.3 only: elsewhere `load` fails and
// every copy is drawn as before.

#include <raylib.h>

#include <cstddef>
#include <vector>

#include "render/occlusion_plan.hpp"

namespace redgem::render_detail {

// What a pass's culling reads besides its plan.
struct CullInputs {
  unsigned int slots = 0;  // the frame's slot buffer, and where the pass's start in it
  std::size_t pass_first = 0;
  int frame_texels_slot = 0;  // the texture unit the frame's records are bound to
  Matrix view_projection{};  // the camera's, unjittered
  float sway_reach = 0.0f;   // meters a copy the wind sways can move
};

class OcclusionCulling {
 public:
  // Compiles the shaders; false (and nothing kept) on a card that cannot.
  bool load();
  void release();
  bool loaded() const { return cull_program_ != 0; }

  // The scattered copies were laid out again: none was seen before.
  void forget_seen(std::size_t records);
  // Whether it knows what `records` scattered copies were seen as (forget_seen was told them).
  bool knows(std::size_t records) const { return loaded() && records == seen_records_; }
  // Sends the pass's plan and keeps the copies seen the frame before (phase 1).
  void start(const render_math::CullPlan& plan, const CullInputs& inputs);
  // Builds the pyramid from `depth` (a single-sample depth texture `width` x `height`) and tests
  // every copy against it (phase 2).
  void test(unsigned int depth, int width, int height);

  // Draws `count` indices (or vertices, when `indexed` is false) of a mesh's vertex array, its copies'
  // slots at `attribute` from `kept_first` on in the kept slots, as many as command `command` says.
  void draw(const Mesh& mesh, int attribute, std::size_t kept_first, std::size_t command) const;
  // How many copies the last pass's culling found seen (list 1), read back from the card.
  std::size_t shaded() const;
  // Leaves no buffer bound where raylib would not expect one.
  void finish_pass() const;

 private:
  void size_pyramid(int width, int height);
  void build_pyramid(unsigned int depth);
  void dispatch(int phase) const;

  unsigned int cull_program_ = 0;
  unsigned int pyramid_program_ = 0;
  unsigned int batches_ = 0;   // the plan's batches
  unsigned int commands_ = 0;  // its draw commands
  unsigned int seen_ = 0;      // a flag a scattered record: seen the frame before
  unsigned int kept_ = 0;      // the lists' slots
  std::size_t kept_capacity_ = 0;
  std::size_t seen_records_ = 0;
  unsigned int pyramid_ = 0;
  int pyramid_width_ = 0;
  int pyramid_height_ = 0;
  int pyramid_levels_ = 0;
  int depth_width_ = 0;
  int depth_height_ = 0;
  std::vector<std::size_t> seen_commands_;  // each culled batch's first command in list 1
  std::size_t batch_count_ = 0;
  std::size_t commands_per_list_ = 0;
  std::size_t slot_count_ = 0;
  CullInputs inputs_;
};

}  // namespace redgem::render_detail
