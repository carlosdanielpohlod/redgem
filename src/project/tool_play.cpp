#include "project/tool_play.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>
#include <vector>

#include "app/game_settings.hpp"
#include "app/scene_files.hpp"
#include "core/translations.hpp"
#include "project/closest_words.hpp"
#include "project/scene_command.hpp"

namespace redgem::tools {
namespace {

constexpr const char* kScratchPrefix = "redgem-run-";

std::vector<std::string> camera_names(const SceneDesc& scene) {
  std::vector<std::string> names;
  for (const NodeDesc& node : scene.nodes) {
    if (node.camera) names.push_back(node.name);
  }
  return names;
}

bool is_camera_named(const NodeDesc& node, const std::string& name) { return node.camera && node.name == name; }

// The lens of the first camera left in the scene, set to `degrees`: the placed or named one
// (each the only one), else the scene's first, as the renderer picks it. Why not, when the
// scene has no camera to put it on.
std::optional<std::string> lens_camera(SceneDesc& scene, float degrees) {
  for (NodeDesc& node : scene.nodes) {
    if (!node.camera) continue;
    node.camera->fov_y_radians = degrees_to_radians(degrees);
    return std::nullopt;
  }
  return tr("project.run.no_camera_for_fov");
}

// The scene a request plays: its pictures (terrain layers, levels of detail) only when it is drawn,
// by a presenter (a shot); a run without one reads what plays alone.
std::variant<SceneDesc, std::string> scene_of(const PlayRequest& request, const Presenter* presenter) {
  std::string error;
  if (!named_scene_file(request.game_dir, request.scene, error)) return error;
  const bool drawn = presenter != nullptr;
  const auto reading = drawn ? TerrainReading::WeightsAndPictures : TerrainReading::Weights;
  std::optional<SceneDesc> scene = read_scene(request.game_dir, request.scene, reading);
  if (!scene) return tr("project.run.scene_unreadable", {{"scene", request.scene}});
  if (const auto problem = choose_camera(*scene, request)) return *problem;
  return std::move(*scene);
}

// Whether a number of steps is one a tool plays: from `least` to kMostSteps.
bool within_steps(double steps, long long least) {
  return std::isfinite(steps) && steps >= static_cast<double>(least) && steps <= static_cast<double>(kMostSteps);
}

// How many steps `length` is, at `steps_per_unit`; nothing when that is fewer than `least` or
// more than a tool plays (or no number at all).
std::optional<long long> steps_from(std::optional<double> length, double steps_per_unit, long long least) {
  if (!length) return std::nullopt;
  const double steps = std::round(*length * steps_per_unit);
  if (!within_steps(steps, least)) return std::nullopt;
  return static_cast<long long>(steps);
}

// What `--frames`, else `seconds_option`, ask for; `otherwise` seconds when neither is given.
std::optional<long long> steps_asked(const ToolLine& line, const char* seconds_option, double otherwise,
                                     double steps_per_second, long long least) {
  if (const auto frames = line.value(kFramesOption)) return steps_from(number_from(*frames), 1.0, least);
  const auto seconds = line.value(seconds_option);
  return steps_from(seconds ? number_from(*seconds) : otherwise, steps_per_second, least);
}

// A name no other run picks, all but surely.
std::string random_digits() {
  std::random_device random;
  return std::to_string(random());
}

}  // namespace

ScratchFolder::ScratchFolder() : path_(std::filesystem::temp_directory_path() / (kScratchPrefix + random_digits())) {
  std::filesystem::remove_all(path_);
  std::filesystem::create_directories(path_);
}

ScratchFolder::~ScratchFolder() {
  std::error_code ignored;
  std::filesystem::remove_all(path_, ignored);
}

std::variant<std::unique_ptr<Engine>, std::string> engine_for(const PlayRequest& request, Presenter* presenter,
                                                              const ScratchFolder& scratch) {
  auto scene = scene_of(request, presenter);
  if (auto* problem = std::get_if<std::string>(&scene)) return *problem;
  EngineOptions options;
  options.game_dir = request.game_dir;
  options.presenter = presenter;
  options.scene_name = request.scene;
  options.fixed_step = true;
  options.random_seed = request.seed;
  options.data_folder = scratch.path();
  return Engine::create(options, std::move(std::get<SceneDesc>(scene)));
}

std::optional<std::string> keep_camera(SceneDesc& scene, const std::string& name) {
  const auto found = std::find_if(scene.nodes.begin(), scene.nodes.end(),
                                  [&name](const NodeDesc& node) { return is_camera_named(node, name); });
  if (found == scene.nodes.end()) {
    return tr("project.run.no_camera", {{"camera", name}, {"cameras", joined(camera_names(scene))}});
  }
  for (NodeDesc& node : scene.nodes) {
    if (!is_camera_named(node, name)) node.camera.reset();
  }
  return std::nullopt;
}

void place_camera(SceneDesc& scene, const CameraPose& pose) {
  for (NodeDesc& node : scene.nodes) node.camera.reset();
  NodeDesc camera;
  camera.name = kPoseCameraName;
  camera.local.position = pose.from;
  camera.local.rotation = quat_look_rotation(pose.look_at - pose.from, Vec3::up());
  camera.camera = CameraDesc{};  // the default lens
  scene.nodes.push_back(std::move(camera));
}

std::optional<std::string> choose_camera(SceneDesc& scene, const PlayRequest& request) {
  if (request.pose) {
    place_camera(scene, *request.pose);
  } else if (request.camera) {
    if (const auto problem = keep_camera(scene, *request.camera)) return problem;
  }
  if (!request.fov_degrees) return std::nullopt;
  return lens_camera(scene, *request.fov_degrees);
}

CameraPose pose_along(const CameraPose& start, Vec3 to, float share) {
  const float held = std::clamp(share, 0.0f, 1.0f);
  const Vec3 from = start.from + (to - start.from) * held;
  return {from, from + (start.look_at - start.from)};
}

bool move_placed_camera(Scene& scene, const CameraPose& pose) {
  const ObjectId camera = scene.find(kPoseCameraName);
  if (camera == kNoObject) return false;
  Transform seat;
  seat.position = pose.from;
  seat.rotation = quat_look_rotation(pose.look_at - pose.from, Vec3::up());
  scene.set_world_transform(camera, seat);
  return true;
}

std::optional<long long> frames_asked(const ToolLine& line, double otherwise, double steps_per_second) {
  return steps_asked(line, kSecondsOption, otherwise, steps_per_second, 1);
}

std::optional<long long> moment_asked(const ToolLine& line, const char* seconds_option, double otherwise,
                                      double steps_per_second) {
  return steps_asked(line, seconds_option, otherwise, steps_per_second, 0);
}

double steps_per_second(const std::filesystem::path& game_dir) { return read_game_settings(game_dir).tick_hz; }

}  // namespace redgem::tools
