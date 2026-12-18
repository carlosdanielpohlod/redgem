#include "app/engine.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include "app/load_progress.hpp"
#include "app/scene_files.hpp"
#include "app/scene_loader.hpp"
#include "core/log.hpp"

namespace redgem {

bool Engine::is_loading_scene() const { return !context_.loading_scene.empty(); }
bool Engine::deterministic_scene_load() const {
  const bool offline = network_.state() == net::NetworkSession::State::Offline;
  const bool repeated = options_.fixed_step || options_.loads_in_one_frame;
  return repeated && !serves_a_room() && offline;
}

bool Engine::wait_for_scene_read(float seconds) { return !scene_load_ || scene_load_->wait_until_ready_for(seconds); }

void Engine::advance_or_loading(float frame_seconds) {
  const FrameProfileScope phase(profiler_, ProfilePhase::Update);
  if (!frozen()) return advance_game(frame_seconds);
  context_.time.delta = 0.0f;
  const float delta = std::max(frame_length(frame_seconds), 0.0f);
  if (context_.level_held) scripts_->wait_for_level(delta);
  scripts_->draw_loading(delta);
}

void Engine::cancel_scene_load() {
  scene_load_.reset();
  drop_activation();
  context_.loading_scene.clear();
  context_.cancel_scene_load = false;
}

void Engine::request_scene(const std::string& name) {
  const bool background = context_.scene_request_async;
  cancel_scene_load();
  context_.loading_error.clear();
  if (background) return begin_scene_load(name);
  const auto reading = presenter_->draws_pictures() ? TerrainReading::WeightsAndPictures : TerrainReading::Weights;
  auto loaded = read_scene(options_.game_dir, name, reading);
  if (!loaded) return;
  switch_to(name, std::move(*loaded));
  log::info("scene '" + name + "' loaded");
}

void Engine::begin_scene_load(const std::string& name) {
  context_.loading_scene = name;
  context_.loading_progress = load_progress::kNone;
  scripts_->begin_loading_screen();
  SceneLoader& loader = options_.scene_loader ? *options_.scene_loader : shared_scene_loader();
  scene_load_ = loader.submit(options_.game_dir, name, presenter_->draws_pictures());
  if (!scene_load_) return finish_scene_load({false, "scene loading queue is full", {}, {}});
  // Offline fixed-step tools wait here, then activate after exactly one loading frame.
  if (deterministic_scene_load()) scene_load_->wait_until_ready();
}

void Engine::poll_scene_load() {
  if (activation_) return advance_activation();
  if (!scene_load_) return;
  track_load_progress();
  auto loaded = scene_load_->take();
  if (!loaded) return;
  for (const auto& [level, text] : loaded->messages) log::write(level, text);
  finish_scene_load(std::move(loaded->loaded));
}

// The scene read is made ready over the next frames; offline fixed-step runs make it ready in this
// one, all at once, so that it starts in the same frame every time.
void Engine::finish_scene_load(LoadResult loaded) {
  const std::string name = context_.loading_scene;
  scene_load_.reset();
  for (const auto& message : loaded.warnings) log::warning(message);
  if (!loaded.ok) return fail_scene_load(name, std::move(loaded.error));
  activation_ = std::make_unique<SceneActivation>(name, std::move(loaded.scene), new_physics_world(),
                                                  reserve_generation(), navigation_to_bake());
  if (deterministic_scene_load()) complete_activation();
}

void Engine::fail_scene_load(const std::string& name, std::string error) {
  cancel_scene_load();
  context_.loading_error = error.empty() ? "scene read failed" : std::move(error);
  log::error("cannot load scene '" + name + "': " + context_.loading_error);
}

void Engine::advance_activation() {
  const FrameBudget budget(options_.activation_time, kActivationSecondsPerFrame);
  const bool ready = activation_->advance(budget, *presenter_, kActivationUploadBytesPerFrame);
  track_load_progress();
  if (ready) complete_activation();
}

void Engine::track_load_progress() {
  context_.loading_progress = std::max(context_.loading_progress, load_progress_now());
}

float Engine::load_progress_now() const {
  if (activation_) return load_progress::while_activating(activation_->progress(*presenter_));
  return scene_load_ ? load_progress::while_reading(scene_load_->progress()) : load_progress::kNone;
}

void Engine::complete_activation() {
  const std::unique_ptr<SceneActivation> incoming = std::move(activation_);
  incoming->make_world();  // (nothing is left, but when it is done all at once)
  cancel_scene_load();     // (nothing to drop: the presenter's readied assets are the scene's)
  context_.loading_progress = load_progress::kAll;
  switch_to(*incoming);
  log::info("scene '" + incoming->name() + "' loaded");
}

void Engine::drop_activation() {
  if (!activation_) return;
  activation_.reset();
  presenter_->drop_prepared_scene();
}

void Engine::forget_pictures_on_card() {
  forget_decoded_pictures();  // (the presenter has the scene's pictures by now)
  release_picture_files(scene_desc_.images, presenter_->pictures_on_card(scene_generation_));
}

void Engine::forget_decoded_pictures() {
  // (The terrains' layer pictures too: the presenter has them on the graphics card by now.)
  for (TerrainLayers& terrain : scene_desc_.terrains) {
    if (!terrain.pictures.empty()) terrain.pictures = {};
  }
  if (scene_desc_.decoded_images.empty()) return;
  scene_desc_.decoded_images.clear();
  scene_desc_.decoded_images.shrink_to_fit();
}
}  // namespace redgem
