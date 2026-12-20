// Engine: starting a game up, part by part.

#include "app/engine.hpp"

#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "app/game_identity.hpp"
#include "app/input_bindings_store.hpp"
#include "app/game_data_location.hpp"
#include "app/scene_bodies.hpp"
#include "app/scene_water.hpp"
#include "app/sound_walls.hpp"
#include "app/scene_files.hpp"
#include "app/splash_screen.hpp"
#include "core/config.hpp"
#include "core/game_files.hpp"
#include "core/log.hpp"
#include "core/translations.hpp"
#include "storage/save_file.hpp"
#include "scene/prefabs.hpp"

namespace redgem {
namespace {

// What muffles the game's sounds, while it has a world. A world in the middle of an overlapped
// step would make the frame wait for it: the sound asks again on the audio's next update.
std::optional<bool> walls_between(const PhysicsWorld* physics, bool stepping, Vec3 from, Vec3 to) {
  if (physics == nullptr) return false;
  if (stepping) return std::nullopt;
  return static_body_between(*physics, from, to);
}

// The clock of a game that ticks that many times a second.
FixedClock clock_for(int tick_hz) {
  return FixedClock(config::tick_seconds(tick_hz), config::kMaxFrameSeconds, config::max_steps_per_frame(tick_hz));
}

// Logs each warning.
void warn_of_all(const std::vector<std::string>& warnings) {
  for (const std::string& warning : warnings) log::warning(warning);
}

// What game.json says that cannot be used, and what the game does instead.
void warn_of_unusable(const GameManifest& manifest) {
  if (!manifest.id_error.empty()) log::warning(manifest.id_error);
  if (!manifest.script_budget_error.empty()) log::warning(manifest.script_budget_error);
  if (!manifest.tick_hz_error.empty()) log::warning(manifest.tick_hz_error);
  warn_of_all(network_problems(manifest));
  if (!manifest.prefab_budget_error.empty()) log::warning(manifest.prefab_budget_error);
  warn_of_all(physics_problems(manifest));
  warn_of_all(manifest.servers_warnings);
  warn_of_all(manifest.navigation_warnings);
  warn_of_all(manifest.movement_warnings);
  warn_of_all(manifest.ui_warnings);
  warn_of_all(manifest.texture_warnings);
}

// What the game's scripts are told of what game.json says.
void describe_game(ScriptContext& context, const GameSettings& settings) {
  context.game_title = settings.title;
  context.server_pins = settings.servers;
  context.send_hz = settings.send_hz;
  context.lag.longest = settings.max_rewind_ms * config::kSecondsPerMillisecond;
  context.ui_reference = settings.ui;
  context.menu_settings = settings.menu;
}

// Whether the game has a scene of that name. (A script names it: a name the system refuses, too long
// for instance, is a scene that is not there, never an exception thrown through the interpreter.)
bool has_scene_file(const std::filesystem::path& game_dir, const std::string& name) {
  return safe_scene_name(name) && game_files::is_file(scene_file(game_dir, name));
}

// The files a game keeps in the folder its engine was given: the developer's when it was given none.
GameDataFiles kept_files(const EngineOptions& options) {
  const bool given = !options.data_folder.empty();
  return game_data_files(given ? options.data_folder : developer_data_folder(options.game_dir));
}

}  // namespace

Engine::Engine(const EngineOptions& options)
    : options_(options),
      images_dir_(options.game_dir / config::kImagesDirName),
      presenter_(options.presenter),
      clock_(clock_for(config::kDefaultTickHz)),
      profiler_(options.profile_time),
      network_watch_(options.network_time) {}

Engine::~Engine() {
  scene_load_.reset();
  keep_bindings();
  // Scripts reference the scene and physics through the context: tear them down first.
  scripts_.reset();
  release_audio();  // (after the scripts: a sound one plays as it goes stops too)
  physics_.reset();
}

std::variant<std::unique_ptr<Engine>, std::string> Engine::create(const EngineOptions& options) {
  try {
    if (options.scene != nullptr) return create(options, SceneDesc(*options.scene));
    auto scene = read_game_scene(options.game_dir);
    if (auto* error = std::get_if<std::string>(&scene)) return *error;
    return create(options, std::move(std::get<SceneDesc>(scene)));
  } catch (const std::exception& error) {
    return std::string(error.what());
  }
}

std::unique_ptr<Engine> Engine::create(const EngineOptions& options, SceneDesc scene) {
  std::unique_ptr<Engine> engine(new Engine(options));
  engine->scene_desc_ = prefabs::resolve(std::move(scene), options.game_dir, read_prefab_limits(options.game_dir));
  engine->initialize();
  return engine;
}

void Engine::initialize() {
  const GameIdentityReading identity = begin_loading();
  const GameManifest manifest = read_game_manifest(options_.game_dir);
  warn_of_unusable(manifest);
  build_world(manifest.settings);
  open_presenter(manifest.settings);
  open_audio();
  open_saves();
  open_player_choices(manifest.settings);
  fill_context(manifest.settings);
  connect_display();
  take_identity(identity);
  open_network(manifest.settings);
  start_scripts(std::chrono::milliseconds(manifest.settings.script_budget_ms));
  network_watch_.restart();  // the network's time starts with the game, not with its loading
}

void Engine::open_network(const GameSettings& settings) {
  network_.validate_movement(settings.movement);
  network_.set_interest_radius(settings.interest_radius);
  // A player hosting is one of the game's players. A dedicated server places as many in a room as
  // it was told (see server/room_choice.hpp), and plays nobody itself.
  network_.set_room_size(serves_a_room() ? net::kMaxPeers : settings.max_players);
  if (serves_a_room()) network_.serve_room(options_.server_room);
}

void Engine::build_world(const GameSettings& settings) {
  clock_ = clock_for(settings.tick_hz);
  collision_layers_ = settings.collision_layers;
  physics_threads_ = chosen_physics_threads(settings);
  max_bodies_ = settings.max_bodies;
  navigation_.configure(settings.navigation);
  scene_ = Scene::from_desc(scene_desc_);
  animations_.reset(scene_desc_.animations, scene_);
  head_aims_.clear();
  limb_reaches_.clear();
  particles_.set_gravity(gravity());
  if (options_.random_seed) particles_.set_seed(*options_.random_seed);
  water_.reset(scene_desc_);
  make_bodies();
  find_water();
}

int Engine::chosen_physics_threads(const GameSettings& settings) const {
  if (serves_a_room()) return config::kDefaultPhysicsThreads;  // (a room draws nothing to overlap)
  return config::bounded_physics_threads(options_.physics_threads.value_or(settings.physics_threads));
}

void Engine::open_presenter(const GameSettings& settings) {
  if (presenter_ == nullptr) {
    // Shown by nobody, the game is as big as its settings say.
    own_presenter_ =
        std::make_unique<NullPresenter>(SurfaceSize{settings.window_width, settings.window_height}, fixed_delta());
    presenter_ = own_presenter_.get();
  }
  read_surface_sizes();
  context_.images_dir = images_dir_;
  context_.measure_text = [this](const std::string& text, int size) {
    return presenter_->font_text_width(text, size, context_.ui_font, options_.game_dir / config::kFontsDirName);
  };
}

void Engine::open_audio() {
  if (options_.audio == nullptr) owned_audio_ = std::make_unique<NullAudio>();
  audio().set_sounds_dir(options_.game_dir / config::kSoundsDirName);
}

void Engine::open_display(const DisplaySettings& game_defaults) {
  context_.display = with_device_quality(options_.display.value_or(game_defaults), presenter_->device_quality());
  presenter_->apply_display(context_.display);  // (a window opened with them already has them)
  follow_players_volumes(context_.display);
}

void Engine::follow_players_volumes(const DisplaySettings& display) {
  if (display.volume != players_volume_) {
    players_volume_ = display.volume;
    audio().set_player_volume(display.volume);
  }
  follow_group_volume(MixGroup::Music, display.music_volume);
  follow_group_volume(MixGroup::Effects, display.effects_volume);
  follow_group_volume(MixGroup::Voice, display.voice_volume);
}

void Engine::follow_group_volume(MixGroup group, float volume) {
  float& followed = players_group_volumes_[mix_group_index(group)];
  if (volume == followed) return;
  followed = volume;
  audio().set_group_volume(group, volume);
}

// The game's sounds end with it, and its player's group volumes, its ducking and its own groups
// with them (the audio may go on sounding for someone else: the editor's previews).
void Engine::release_audio() {
  if (!audio_open()) return;  // (the engine failed to start before it had any)
  audio().stop_sounds();
  for (const MixGroup group : kMixGroups) follow_group_volume(group, kFullVolume);
  audio().reset_music_ducking();
  audio().forget_game_groups();
  audio().set_occlusion(OcclusionSettings{});
  audio().set_doppler(kRealDoppler);
  audio().set_listener(AudioListener{});  // (the game's ears, and how they moved, end with it)
  audio().set_occlusion_query(nullptr);   // (the world goes after it)
}

void Engine::connect_display() {
  context_.apply_display = [this](const DisplaySettings& display) {
    presenter_->apply_display(display);
    follow_players_volumes(display);
  };
  if (keeps_display(options_.display_kept_in)) {
    context_.save_display = [this](const DisplaySettings& display, std::string& error) {
      return keep_display(*options_.display_kept_in, display, error);
    };
  }
  context_.display_modes = [this] { return presenter_->display_modes(); };
}

void Engine::open_saves() {
  if (options_.save != nullptr) return;  // its runner's
  // A server's room with no store of the server's: what it saves lasts for the match.
  if (serves_a_room()) {
    save_ = std::make_unique<SaveFile>();
    return;
  }
  save_ = std::make_unique<SaveFile>(options_.save_file.empty() ? kept_files(options_).save : options_.save_file);
}

void Engine::open_player_choices(const GameSettings& settings) {
  open_display(settings.display);
  open_bindings();
}

void Engine::open_bindings() {
  std::vector<std::string> problems;
  input_.bindings().declare(read_game_input(options_.game_dir, problems));
  for (const std::string& problem : problems) log::warning(problem);
  bindings_file_ = chosen_bindings_file();
  if (!bindings_file_.empty()) read_player_bindings(bindings_file_, input_.bindings());
  kept_bindings_ = player_bindings_text(input_.bindings());
}

std::filesystem::path Engine::chosen_bindings_file() const {
  if (!options_.bindings_file.empty()) return options_.bindings_file;
  if (serves_a_room()) return {};  // (a room has no players of its own)
  return kept_files(options_).bindings;
}

void Engine::keep_bindings() {
  if (!bindings_changed_) return;
  bindings_changed_ = false;
  std::string text = player_bindings_text(input_.bindings());
  if (bindings_file_.empty() || text == kept_bindings_) return;
  if (!write_player_bindings_text(bindings_file_, text)) {
    log::warning("could not keep the players' bindings in " + bindings_file_.string());
    return;
  }
  kept_bindings_ = std::move(text);
}

void Engine::connect_effects() {
  context_.animations = &animations_;
  context_.head_aims = &head_aims_;
  context_.limb_reaches = &limb_reaches_;
  context_.particles = &particles_;
  context_.particle_emitters = &particle_emitters_;
  context_.decals = &decals_;
  context_.renders_particles = options_.presenter != nullptr;
  decals_.start_over(context_.renders_particles ? &scene_ : nullptr, scene_desc_);  // the first scene's
  context_.debug_draw = options_.presenter != nullptr ? &debug_draw_ : nullptr;
}

// The frame's statistics, and where the scripts' profile is exported to.
void Engine::connect_profiling() {
  context_.profiler = &profiler_;
  context_.script_profile_file = kept_files(options_).script_profile;
}

void Engine::connect_world() {
  context_.scene = &scene_;
  context_.scene_desc = &scene_desc_;
  context_.physics = physics_.get();
  context_.navigation = &navigation_;
  context_.water = &water_.surfaces();
  context_.bake_navigation = [this] { bake_navigation(); };
  context_.drawn_transform = [this](ObjectId id) { return render_poses_.drawn(scene_, id, drawn_share()); };
  connect_lag_compensation();
}

void Engine::connect_lag_compensation() {
  context_.lag.track = [this](ObjectId id) { lag_.track(scene_, id); };
  context_.lag.shown = [this](ObjectId id, double at) { lag_.shown_at(id, at); };
  context_.lag.rewind = [this](double time) { return rewind_to(time); };
  context_.lag.restore = [this] { lag_.restore(scene_, *physics_); };
}

std::optional<double> Engine::rewind_to(double time) {
  if (!network_.hosting()) return std::nullopt;
  const double went = lag_.clamped(time, network_.clock());
  if (!lag_.rewind(scene_, *physics_, went)) return std::nullopt;
  return went;
}

void Engine::record_lag() {
  if (!network_.hosting()) return lag_.tidy(scene_);  // (a guest keeps nothing, and forgets what is gone)
  lag_.set_longest(context_.lag.longest);
  lag_.record(scene_, *physics_, network_.clock());
}

void Engine::connect_network() {
  context_.network = &network_;
  context_.discovery = &discovery_;
  context_.http = &http_;
}

void Engine::connect_audio() {
  context_.audio = &audio();
  audio().set_occlusion_query(
      [this](Vec3 from, Vec3 to) { return walls_between(physics_.get(), step_in_flight_, from, to); });
}

void Engine::fill_context(const GameSettings& settings) {
  connect_saves();
  connect_effects();
  connect_network();
  describe_game(context_, settings);
  connect_audio();
  connect_world();
  context_.input = &input_;
  context_.time.fixed_delta = fixed_delta();
  connect_profiling();
  context_.scene_name = options_.scene_name;
  connect_context();
}

GameIdentityReading Engine::begin_loading() {
  GameIdentityReading identity = read_game_identity(options_.game_dir);
  show_splash(options_.presenter, options_.game_dir, identity.identity);  // (while the world is built)
  return identity;
}

void Engine::take_identity(const GameIdentityReading& identity) {
  if (!identity.error.empty()) log::warning(tr("game.identity.unusable", {{"error", identity.error}}));
  context_.game_version = identity.identity.version;
}

// A script moved, turned or scaled an object: its body goes along (a scaled one is made anew).
void Engine::follow_transform_write(ObjectId id, TransformWrite write) {
  if (write == TransformWrite::Scale) return rebuild_scaled(id);
  bodies::follow_write(scene_, *physics_, id, write);
  if (water_teleport_write(*physics_, id, write)) water_.forget(scene_.handle(id));
}

void Engine::connect_context() {
  connect_object_checkpoints();
  context_.on_bindings_changed = [this] { bindings_changed_ = true; };
  context_.on_transform_written = [this](ObjectId id, TransformWrite write) { follow_transform_write(id, write); };
  context_.spawn = [this](const SpawnRequest& request) { return spawn(request); };
  context_.make_object = [this](const NodeDesc& node, const SpawnRequest& request) {
    return make_object(node, request);
  };
  context_.spawn_prefab = [this](const std::string& file, const SpawnRequest& request) {
    return spawn_prefab(file, request);
  };
  context_.scene_exists = [this](const std::string& name) { return has_scene_file(options_.game_dir, name); };
}

void Engine::start_scripts(std::chrono::milliseconds script_budget) {
  scripts_ =
      std::make_unique<ScriptHost>(context_, options_.game_dir / config::kScriptsDirName, options_.live_script_reload);
  scripts_->vm().set_budget(script_budget);
  seed_scripts();
  scripts_->attach_scripts();
  scripts_->run_scene_script(context_.scene_name);
}

void Engine::seed_scripts() {
  if (!options_.random_seed) return;
  mrb_state* mrb = scripts_->vm().state();
  scripts_->vm().call(mrb_top_self(mrb), "srand", {mrb_int_value(mrb, *options_.random_seed)});
}

bool Engine::audio_open() const { return options_.audio != nullptr || owned_audio_ != nullptr; }

AudioSystem& Engine::audio() { return options_.audio != nullptr ? *options_.audio : *owned_audio_; }

}  // namespace redgem
