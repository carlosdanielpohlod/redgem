#include "app/scene_loader.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <utility>

#include "app/load_progress.hpp"
#include "app/scene_files.hpp"
#include "app/terrain_files.hpp"
#include "core/wait_length.hpp"
#include "core/log.hpp"
#include "core/safe_path.hpp"
#include "core/short_text.hpp"
#include "render/texture_loading.hpp"

namespace redgem {
namespace {

constexpr std::size_t kMaxReadMessages = 128;  // plus one notice when further messages are dropped
constexpr std::size_t kMaxReadMessageBytes = 2048;

void capture_message(SceneLoad::Messages& messages, log::Level level, const std::string& text) {
  if (messages.size() > kMaxReadMessages) return;
  if (messages.size() == kMaxReadMessages) {
    messages.emplace_back(log::Level::Warning, "additional scene read diagnostics were dropped");
    return;
  }
  std::string bounded(utf8_prefix(text, kMaxReadMessageBytes));
  if (bounded.size() < text.size()) bounded += "...";
  messages.emplace_back(level, std::move(bounded));
}

// How far the read has come as `decoded` (0 to 1) of the pictures are: the file is parsed by then.
float read_share(float decoded) {
  using namespace load_progress;
  return kParsedShare + (kAll - kParsedShare) * decoded;
}

// Reads the scene, then decodes its pictures when asked to and there is a scene, saying to
// `report` how far it has come.
LoadResult read_and_decode(const SceneLoader::Reader& reader, const std::filesystem::path& game,
                           const std::string& name, bool decode_pictures, const ProgressReport& report) {
  LoadResult loaded = reader(game, name);
  if (!loaded.ok) return loaded;
  // (A game that draws nothing, a dedicated server, needs the terrains' weights alone.)
  attach_terrain_layers(loaded.scene, game,
                        decode_pictures ? TerrainReading::WeightsAndPictures : TerrainReading::Weights);
  report(load_progress::kParsedShare);
  if (decode_pictures) decode_scene_pictures(loaded.scene, [&](float decoded) { report(read_share(decoded)); });
  prepare_played_meshes(loaded.scene, decode_pictures);
  report(load_progress::kAll);
  return loaded;
}

LoadResult invoke_reader(const SceneLoader::Reader& reader, const std::filesystem::path& game, const std::string& name,
                         bool decode_pictures, const ProgressReport& report) {
  try {
    return read_and_decode(reader, game, name, decode_pictures, report);
  } catch (const std::exception& error) {
    return {false, error.what(), {}, {}};
  } catch (...) {
    return {false, "scene reader failed", {}, {}};
  }
}
}  // namespace

std::optional<SceneLoad::Result> SceneLoad::take() {
  const std::lock_guard<std::mutex> hold(mutex_);
  return std::exchange(result_, std::nullopt);
}
void SceneLoad::finish(LoadResult result, Messages messages) {
  {
    const std::lock_guard<std::mutex> hold(mutex_);
    result_ = Result{std::move(result), std::move(messages)};
  }
  ready_.notify_all();
}
void SceneLoad::report(float share) {
  float was = progress_.load();
  while (share > was && !progress_.compare_exchange_weak(was, share)) {
  }
}
void SceneLoad::wait_until_ready() {
  std::unique_lock<std::mutex> hold(mutex_);
  ready_.wait(hold, [this] { return result_.has_value(); });
}
bool SceneLoad::wait_until_ready_for(float seconds) {
  std::unique_lock<std::mutex> hold(mutex_);
  return ready_.wait_for(hold, wait_length(seconds), [this] { return result_.has_value(); });
}

SceneLoader::SceneLoader(Reader reader) : reader_(std::move(reader)), worker_([this] { run(); }) {}
SceneLoader::~SceneLoader() {
  {
    const std::lock_guard<std::mutex> hold(mutex_);
    stopping_ = true;
    queue_.clear();
  }
  changed_.notify_one();
  worker_.join();
}

std::shared_ptr<SceneLoad> SceneLoader::submit(const std::filesystem::path& game, const std::string& name,
                                               bool decode_pictures) {
  const std::lock_guard<std::mutex> hold(mutex_);
  discard_abandoned();
  if (outstanding_.size() >= kOutstandingLimit) return {};
  auto result = std::make_shared<SceneLoad>();
  outstanding_.push_back(result);
  queue_request({game, name, result, decode_pictures});
  changed_.notify_one();
  return result;
}

void SceneLoader::queue_request(Request request) {
  try {
    if (request.game.empty()) request.game = std::filesystem::current_path();
    request.game = std::filesystem::absolute(request.game);
    queue_.push_back(std::move(request));
  } catch (const std::exception& error) {
    if (auto slot = request.result.lock()) slot->finish({false, error.what(), {}, {}});
  }
}

void SceneLoader::discard_abandoned() {
  const auto expired_slot = [](const auto& slot) { return slot.expired(); };
  outstanding_.erase(std::remove_if(outstanding_.begin(), outstanding_.end(), expired_slot), outstanding_.end());
  const auto abandoned = [](const Request& request) { return request.result.expired(); };
  queue_.erase(std::remove_if(queue_.begin(), queue_.end(), abandoned), queue_.end());
}

std::optional<SceneLoader::Request> SceneLoader::next() {
  std::unique_lock<std::mutex> hold(mutex_);
  changed_.wait(hold, [this] { return stopping_ || !queue_.empty(); });
  if (stopping_) return std::nullopt;
  Request request = std::move(queue_.front());
  queue_.pop_front();
  return request;
}

SceneLoad::Result SceneLoader::read(const Request& request) {
  SceneLoad::Result result;
  const log::Capture quiet(
      [&](log::Level level, const std::string& text) { capture_message(result.messages, level, text); });
  result.loaded = invoke_reader(reader_, request.game, request.name, request.decode_pictures,
                                [&request](float share) { report(request, share); });
  return result;
}

void SceneLoader::report(const Request& request, float share) {
  if (auto slot = request.result.lock()) slot->report(share);
}

void SceneLoader::run() {
  while (auto request = next()) {
    if (request->result.expired()) continue;
    auto result = read(*request);
    if (auto slot = request->result.lock()) slot->finish(std::move(result.loaded), std::move(result.messages));
  }
}

LoadResult read_scene_data(const std::filesystem::path& game, const std::string& name) {
  LoadResult result;
  if (!safe_asset_name(name)) {
    result.error = "unsafe scene name";
    return result;
  }
  const auto file = scene_file(game, name);
  if (!file_inside(game, file.lexically_relative(game))) {
    result.error = "scene must be a regular file inside the game without symbolic links";
    return result;
  }
  return load_gltf_scene(file.string());
}

void decode_scene_pictures(SceneDesc& scene, const ProgressReport& on_progress) {
  scene.decoded_images.clear();
  scene.decoded_images.reserve(scene.images.size());
  const std::vector<PictureUse> uses = picture_uses(scene.materials, scene.images.size());
  for (std::size_t i = 0; i < scene.images.size(); ++i) {
    // A fallback nothing shows because its texture shows its KTX2 picture stays undecoded.
    const bool unshown = scene.images[i].unshown_fallback && !picture_shown(scene.materials, static_cast<int>(i));
    scene.decoded_images.push_back(unshown ? DecodedPicture{}
                                           : render_detail::decode_scene_picture(scene.images[i], uses[i]));
    if (on_progress) on_progress(load_progress::share_of(i + 1, scene.images.size()));
  }
}

SceneLoader& shared_scene_loader() {
  static SceneLoader loader(read_scene_data);
  return loader;
}
}  // namespace redgem
