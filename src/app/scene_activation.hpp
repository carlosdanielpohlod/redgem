#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/presenter.hpp"
#include "core/frame_budget.hpp"
#include "navigation/navigation.hpp"
#include "physics/physics_world.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

// What making a scene ready may take of each loading frame: about this much of its time (a
// frame of a 60 Hz game is 16.7 ms), and this many bytes sent to the graphics card.
inline constexpr double kActivationSecondsPerFrame = 0.004;
inline constexpr std::size_t kActivationUploadBytesPerFrame = std::size_t{8} * 1024 * 1024;

// A scene that was read, made ready to run a share at a time while the scene before it still runs
// and the loading screen is drawn: its objects when it is made, then its bodies, a batch a frame
// within the frame's time, then its navigation grid (when the game bakes one as each scene loads),
// a share of its columns a frame, then what it is drawn with, a bounded number of bytes a frame.
// Its scripts start once it is all ready, when it takes the running scene's place
// (Engine::switch_to).
class SceneActivation {
 public:
  // `physics` is the empty world its bodies go into; `generation` the one it will be shown under;
  // `navigation` the settings its grid is baked with, none when it bakes none.
  SceneActivation(std::string name, SceneDesc desc, std::unique_ptr<PhysicsWorld> physics, int generation,
                  std::optional<NavSettings> navigation = std::nullopt);
  SceneActivation(const SceneActivation&) = delete;
  SceneActivation& operator=(const SceneActivation&) = delete;

  // Does this frame's share: at least one piece of work, then more while `budget` lasts, and at
  // most `upload_bytes` (at least one asset) sent to `presenter`. True once all of it is done.
  bool advance(const FrameBudget& budget, Presenter& presenter, std::size_t upload_bytes);
  // How much of it is ready, 0 to 1 (see load_progress.hpp): its bodies made, its grid baked and
  // what `presenter` has readied of what it is drawn with.
  float progress(const Presenter& presenter) const;
  // Gives every object its body and bakes its navigation grid now, however long it takes.
  void make_world();
  // The navigation grid baked, once (none when it bakes none); `report` says how the bake went.
  std::optional<NavGrid> take_navigation(NavBakeReport& report);

  const std::string& name() const { return name_; }
  int generation() const { return generation_; }
  SceneDesc& desc() { return desc_; }
  Scene& scene() { return scene_; }
  std::unique_ptr<PhysicsWorld> take_physics() { return std::move(physics_); }

 private:
  // Makes bodies while the frame's time lasts, one at least.
  void make_bodies(const FrameBudget& budget);
  void make_next_body();
  bool bodies_made() const { return next_body_ >= waiting_.size(); }
  // Whether the bodies (then the grid) are all made, with time left in this frame for what follows;
  // each makes some first while the frame's time lasts.
  bool bodies_ready(const FrameBudget& budget);
  bool navigation_ready(const FrameBudget& budget);
  // Probes the grid's columns while the frame's time lasts, one at least. True once it is baked.
  bool bake_navigation(const FrameBudget& budget);
  NavBakeJob& navigation_job();
  bool navigation_baked() const { return !navigation_ || navigation_baked_; }
  void finish_navigation();

  std::string name_;
  SceneDesc desc_;
  Scene scene_;  // (made of desc_, so after it)
  std::unique_ptr<PhysicsWorld> physics_;
  std::vector<ObjectId> waiting_;  // the objects whose bodies are made, in this order
  std::size_t next_body_ = 0;
  int generation_ = 0;
  std::optional<NavSettings> navigation_;
  std::unique_ptr<NavBakeJob> navigation_job_;  // made once the bodies are, and what it probes
  bool navigation_baked_ = false;
  std::optional<NavGrid> grid_;
  NavBakeReport report_;
};

}  // namespace redgem
