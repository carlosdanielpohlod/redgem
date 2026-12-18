#pragma once

// A game played by a tool (`redgem run`, `redgem shot`): the same run every time (each frame one
// fixed step, nothing pressed, no sound), on the scene asked for, saving into a folder of the
// run's own that goes with it, so that it never reads or changes a player's progress.

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "app/engine.hpp"
#include "app/presenter.hpp"
#include "core/math.hpp"
#include "core/config.hpp"
#include "project/tool_line.hpp"

namespace redgem::tools {

// The options every tool that plays a game reads.
inline constexpr const char* kSceneOption = "--scene";
inline constexpr const char* kSecondsOption = "--seconds";
inline constexpr const char* kFramesOption = "--frames";

// Where a camera of a tool's own looks from, and the point it looks at.
struct CameraPose {
  Vec3 from;
  Vec3 look_at;
};

// What the camera a pose places is called.
inline constexpr const char* kPoseCameraName = "Tool Camera";

// What to play.
struct PlayRequest {
  std::filesystem::path game_dir;
  std::string scene;                      // "main" is scene.glb
  std::optional<std::string> camera;      // the object whose camera shows the game (else the first camera)
  std::optional<std::uint32_t> seed = 0;  // tools repeat the same stream unless given another seed
  std::optional<CameraPose> pose{};       // a still camera of its own placed there, in place of camera
  // The lens of the camera that shows the game, vertical degrees (5 to 150, as camera_fov),
  // in place of its own; the pose camera's own is the default 45.
  std::optional<float> fov_degrees{};
};

// A folder of one run's own, empty as it starts and gone with it.
class ScratchFolder {
 public:
  ScratchFolder();
  ~ScratchFolder();
  ScratchFolder(const ScratchFolder&) = delete;
  ScratchFolder& operator=(const ScratchFolder&) = delete;

  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

// The game of `request` ready to play, shown by `presenter` (nobody when null), saving in
// `scratch`; why it cannot be played otherwise.
std::variant<std::unique_ptr<Engine>, std::string> engine_for(const PlayRequest& request, Presenter* presenter,
                                                              const ScratchFolder& scratch);

// Leaves the camera of the object `name` the only one of the scene, so it is the one that shows
// it. Why not, when no object of that name has a camera (the cameras there are, listed).
std::optional<std::string> keep_camera(SceneDesc& scene, const std::string& name);

// The camera `request` asks for made the scene's showing one: one placed at its pose, the one it
// names (each then the scene's only camera), or the scene's first. Its lens is the request's
// fov_degrees when given. Why not, when the named camera is not there, or a lens is asked for
// and the scene has no camera to put it on.
std::optional<std::string> choose_camera(SceneDesc& scene, const PlayRequest& request);

// Leaves a still camera at `pose` the only one of the scene (no script moves it), so it shows the
// scene from there.
void place_camera(SceneDesc& scene, const CameraPose& pose);

// The pose `share` (0 to 1) of the way from `start` to `to`, looking the same way all along: a walk
// or a flight along a straight line.
CameraPose pose_along(const CameraPose& start, Vec3 to, float share);
// Moves the camera place_camera placed to `pose`; false when the scene has none (another scene was
// loaded since).
bool move_placed_camera(Scene& scene, const CameraPose& pose);

// The most a tool plays a game for, in fixed steps: an hour of a game at the fastest tick (so an
// hour of any game, which `--seconds` turns into its own steps).
inline constexpr long long kSecondsPerHour = 60LL * 60LL;
inline constexpr long long kMostSteps = kSecondsPerHour * config::kMaxTickHz;

// How many fixed steps of play `--seconds` or `--frames` ask for; `otherwise` seconds when they
// say nothing. Nothing when what they say is no length (one step at least, kMostSteps at most).
std::optional<long long> frames_asked(const ToolLine& line, double otherwise, double steps_per_second);
// The moment `--frames`, else `seconds_option`, ask for, in steps from the start (0 is the start);
// `otherwise` seconds when they say nothing. Nothing when it is before the start or past kMostSteps.
std::optional<long long> moment_asked(const ToolLine& line, const char* seconds_option, double otherwise,
                                      double steps_per_second);
// How many fixed steps the game in that folder plays a second (its game.json's "tick_hz"): a
// tool's steps are the game's.
double steps_per_second(const std::filesystem::path& game_dir);

}  // namespace redgem::tools
