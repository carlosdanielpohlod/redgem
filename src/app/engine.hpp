#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <map>
#include <set>
#include <optional>
#include <string>
#include <variant>
#include <utility>
#include <vector>

#include "audio/audio.hpp"
#include "core/config.hpp"
#include "core/fixed_clock.hpp"
#include "core/stopwatch.hpp"
#include "core/frame_profiler.hpp"
#include "render/debug_draw.hpp"
#include "input/input.hpp"
#include "net/http/http_client.hpp"
#include "net/discovery/lan_discovery.hpp"
#include "net/network_session.hpp"
#include "navigation/navigation.hpp"
#include "physics/overlapped_physics_world.hpp"
#include "physics/physics_world.hpp"
#include "render/hud.hpp"
#include "scene/animation/animation_player.hpp"
#include "scene/animation/foot_plant.hpp"
#include "scene/animation/head_aim.hpp"
#include "scene/animation/limb_reach.hpp"
#include "scene/decals.hpp"
#include "scene/object_state.hpp"
#include "scene/particles.hpp"
#include "scene/particle_emitters.hpp"
#include "scene/water_interactions.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/prefab_import.hpp"
#include "app/game_display.hpp"
#include "app/game_settings.hpp"
#include "app/game_identity.hpp"
#include "app/presenter.hpp"
#include "app/lag_history.hpp"
#include "app/render_poses.hpp"
#include "app/scene_activation.hpp"
#include "storage/save_store.hpp"
#include "storage/save_slots.hpp"
#include "script/script_context.hpp"
#include "script/script_host.hpp"

namespace redgem {
class SceneLoader;
class SceneLoad;
struct LoadResult;

struct EngineOptions {
  std::filesystem::path game_dir;
  // Who shows the game, which has to outlive the engine. Without one nobody does (a test, a
  // server): the game is as big as its settings say and every frame takes one fixed step.
  Presenter* presenter = nullptr;
  // Run this in-memory scene instead of loading game_dir/scene.glb (a scene being edited).
  const SceneDesc* scene = nullptr;
  // What scripts call the scene the game starts on (Game.scene_name, its <name>_scene.rb): another
  // than "main" when the editor plays one of the game's other scenes.
  std::string scene_name = config::kMainSceneName;
  // Where the game's keys, mouse and gamepad come from, which has to outlive the engine: the
  // devices of the window it is shown in, a view that hands on what happens inside it, a program
  // that plays the game. Without one nothing is pressed until scripted_input() says so.
  InputSource* input = nullptr;
  // Every frame advances the game by exactly one fixed step, however long it really took: the same
  // run gives the same game every time. Nothing else selects it.
  bool fixed_step = false;
  // A scene loaded in the background is waited for and made ready after exactly one loading frame,
  // as with fixed_step, so a game played with planned input meets it on the same frame every time.
  bool loads_in_one_frame = false;
  // Only the editor enables live behaviour reload; shipped games do not poll their scripts.
  bool live_script_reload = false;
  // A reproducible random stream, seeded before any game scripts are loaded.
  std::optional<std::uint32_t> random_seed{};
  // How the game is shown when it starts (Settings): what its game.json says when none.
  std::optional<DisplaySettings> display;
  // Where Settings.save keeps them for the next runs. None: they last for this run only, and
  // nothing a player kept is read or written (see keeps_display).
  std::optional<DisplayKeeping> display_kept_in;
  // The folder the game keeps its save and its players' bindings in (see app/game_data_location.hpp):
  // a player's own run gives the players' folder (players_data_folder). Empty: the developer's
  // (developer_data_folder), so that the editor's Play and every other run of a developer's never
  // touch what a player of the game kept.
  std::filesystem::path data_folder;
  // Where Save keeps the game's data. Empty: save.json in data_folder.
  std::filesystem::path save_file;
  // Where the players' bindings of the game's actions are kept (Input.bind). Empty: bindings.json
  // in data_folder, or nowhere for a server's room.
  std::filesystem::path bindings_file;
  // What Save keeps the game's data in, kept by whoever runs the engine, which it has to outlive
  // (a dedicated server's, shared by its rooms). save_file is not looked at then.
  SaveStore* save = nullptr;
  // What the game sounds through, which has to outlive the engine. Without one it is silent.
  AudioSystem* audio = nullptr;
  // Plays the game as a room of a dedicated server (redgem-server), under this code: online from
  // the start as the game's host, with no player of its own (Network.server?), and, without a
  // `save` of the server's, what it saves kept for this match only. Empty: an ordinary game.
  std::string server_room;
  // Where the network reads the real time its timeouts count (a join that gets no answer, a
  // decision that never comes): the computer's steady clock when empty. Frames do not count: a
  // game with nobody to show it plays them faster than real time. Tests that play frames to see
  // a timeout give a reading that follows them.
  Stopwatch::Reading profile_time;  // foreground profiling clock; empty uses the steady clock
  Stopwatch::Reading network_time;
  // A borrowed reader (must outlive the engine); otherwise one process-wide worker is shared.
  SceneLoader* scene_loader = nullptr;
  // The threads that solve the game's physics, in place of what game.json's "physics" section says
  // (see physics/physics_threads.hpp). More than one also overlaps each frame's last physics step
  // with the drawing of the frame (see Engine::frame). A dedicated server's room, which draws
  // nothing, always solves its physics on one.
  std::optional<int> physics_threads;
  // Where the time a scene read in the background takes to be made ready is counted, each loading
  // frame taking about kActivationSecondsPerFrame of it: the steady clock when empty. Tests give a
  // counter, never the real time.
  Stopwatch::Reading activation_time;
};

// Wires scene, physics, scripts and input together and runs the game loop. It opens no window and
// draws nothing: each frame is handed to its presenter.
class Engine {
 public:
  // Returns the engine or an error message.
  static std::variant<std::unique_ptr<Engine>, std::string> create(const EngineOptions& options);
  // The engine of a game whose first scene was already read (see read_game_scene): for whoever
  // has to know that the game can start before making what it is shown in. `options.scene` is
  // not looked at.
  static std::unique_ptr<Engine> create(const EngineOptions& options, SceneDesc scene);
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Runs until the presenter has nowhere left to show the game or a script quits, each frame as
  // long as the presenter says the last one took. Returns the exit code.
  int run();
  // Copies a prefab (or any object) into the running game with physics and scripts, as the request
  // says (see SpawnRequest). Returns the new root object.
  ObjectId spawn(const SpawnRequest& request);
  ObjectId spawn_prefab(const std::string& file, const SpawnRequest& request);
  // A new object of a node made in code (ScriptContext::make_object).
  ObjectId make_object(const NodeDesc& node, const SpawnRequest& request);
  // The hit boxes among new objects (made, spawned or copied with a character) are kept where their
  // bones are from then on (snap_hitboxes).
  bool is_hitbox(ObjectId id) const;
  void note_hitboxes(const std::vector<std::pair<ObjectId, ObjectId>>& copies);
  const prefabs::Source& load_runtime_prefab(const std::string& file);
  // The rest of a spawn, for its (original, copy) pairs (kNoObject originals: made from a prefab file).
  ObjectId finish_spawn(const std::vector<std::pair<ObjectId, ObjectId>>& copies, const SpawnRequest& request);
  // Simulates one frame and hands it to the presenter. With fixed_step it always advances
  // exactly one fixed step.
  //
  // A game whose physics is solved on more than one thread draws frame N while the physics steps
  // frame N+1: the frame's last fixed step runs its scripts (fixed_update) in place, as every step
  // does, and once the frame's update has run too, the world takes that step on a thread of its
  // own, with what the scripts left it, while the frame is handed to the presenter. The next
  // frame's game update waits for it first (the sync point: after the frame's input, network and
  // web callbacks, where the step would have run in place, and never while a scene loads), and
  // only then puts the objects where their bodies went and tells the scripts of the contacts. The
  // scene's transforms are the scripts' copy of the bodies, and the world the physics thread's: no
  // script ever runs while the world steps, and the frame drawn shows the transforms as they were
  // before the step. With one thread every step is done in place.
  void frame(float frame_seconds);
  // Hands the game as it is now to the presenter again, without advancing it (a paused game
  // whose view has to be drawn anew).
  void present();

  // Whether a script quit or the presenter has nowhere left to show the game.
  bool finished() const;

  Scene& scene() { return scene_; }
  // What the running scene is made of, with what scripts added to it (Grass.field's blade meshes).
  const SceneDesc& scene_desc() const { return scene_desc_; }
  PhysicsWorld& physics() { return *physics_; }
  ScriptHost& scripts() { return *scripts_; }
  ScriptContext& script_context() { return context_; }
  // What the game reads without an `input` of its options: nothing is pressed until the code
  // that runs the engine says so.
  ScriptedInputSource& scripted_input() { return scripted_input_; }
  // Scene currently running ("main" is scene.glb).
  const std::string& scene_name() const { return context_.scene_name; }
  // Sleeps until the scene being read in the background is read, `seconds` at most: for a tool or
  // a test with nothing to do until then. Whether nothing is being read now. That is not "the scene
  // is ready": a scene read still takes frames to be made ready, and a load that failed or was
  // given up reads nothing either.
  bool wait_for_scene_read(float seconds);
  AudioSystem& audio();
  bool audio_open() const;  // whether audio() has something to sound through
  // Who shows the game: the presenter of its options, or the nobody it made for itself.
  Presenter& presenter() { return *presenter_; }
  // The seconds of one fixed step: 1 / game.json's "tick_hz" (Time.fixed_delta). A tool that plays
  // the game a step a frame hands each frame this.
  float fixed_delta() const { return clock_.fixed_delta(); }
  AnimationPlayer& animations() { return animations_; }
  net::NetworkSession& network() { return network_; }
  // The game's web requests (HTTP in Ruby).
  net::HttpClient& http() { return http_; }
  // Starts the behaviours that did not start yet, unless the world is frozen (a level loading, or
  // the machines of a network game waiting for each other to have the next one).
  void start_scripts();

 private:
  // A hit box with a body, and the size (its world scale) the body was made at.
  struct HitboxBody {
    ObjectHandle handle;
    Vec3 scale;
  };

  explicit Engine(const EngineOptions& options);

  // Starting up, in this order (the first scene is in place by then).
  void initialize();
  // The scene, its animations and its bodies, which collide as game.json's layers say; and how
  // its navigation grid is baked.
  void build_world(const GameSettings& settings);
  // Bakes the running scene's navigation grid now, and logs what it cost.
  void bake_navigation();
  // The settings a scene being made ready bakes its grid with: none when the game bakes none as
  // each scene loads.
  std::optional<NavSettings> navigation_to_bake() const;
  void adopt_navigation(SceneActivation& incoming);
  void report_bake(const NavBakeReport& report);
  void open_presenter(const GameSettings& settings);
  void open_audio();
  void open_saves();
  // The player's display settings, as they were kept; and what changes and keeps them (Settings).
  void open_display(const DisplaySettings& game_defaults);
  void connect_display();
  // Passes on what changed of the player's volumes: the master's and each group's.
  void follow_players_volumes(const DisplaySettings& display);
  void follow_group_volume(MixGroup group, float volume);
  void release_audio();
  // What the player chose of the game: its display settings, and the keys of its actions.
  void open_player_choices(const GameSettings& settings);
  // The game's actions and axes (game.json), and what its players bound them to.
  void open_bindings();
  std::filesystem::path chosen_bindings_file() const;
  // Writes the players' bindings when a script changed them since the last frame, and they are
  // not what the file already holds: once a frame at most, at the frame's end, and when the
  // game ends.
  void keep_bindings();
  // Whether the game is a room of a dedicated server (see EngineOptions::server_room).
  bool serves_a_room() const { return !options_.server_room.empty(); }
  // The network's movement checks (game.json's, which a script may change later), and the
  // dedicated server's room, before any script asks for either.
  void open_network(const GameSettings& settings);
  void connect_effects();
  // The network, the search for games on it, and web requests, for the scripts.
  void connect_network();
  // The sound, its occlusion asked of the bodies between a voice and the listener.
  void connect_audio();
  // The scene, its bodies and its navigation, for the scripts.
  void connect_world();
  // Physics.rewind's hooks (ScriptContext::LagCompensation).
  void connect_lag_compensation();
  // Rewinds what the host keeps to where it was shown at `time`, clamped; the time it went to, or
  // nothing when this machine is not the host or is rewound already.
  std::optional<double> rewind_to(double time);
  // Keeps, on the host, where this frame showed the objects the network keeps in step (elsewhere,
  // only forgets what is gone).
  void record_lag();
  void connect_saves();
  void select_save_slot(const std::string& name);
  void fill_context(const GameSettings& settings);
  // What game.json says the game is (its version, for Game.version).
  // What game.json says the game is, read once; its splash picture shown while the rest loads.
  GameIdentityReading begin_loading();
  void take_identity(const GameIdentityReading& identity);
  void connect_context();
  void follow_transform_write(ObjectId id, TransformWrite write);
  void connect_profiling();
  void connect_object_checkpoints();
  nlohmann::json capture_object_checkpoint(ObjectHandle object);
  void put_back_state(ObjectId id, const ObjectState& state);
  void restore_object_checkpoint(ObjectHandle object, const nlohmann::json& data);
  // (With the time each call into them may take: game.json's script_budget_ms.)
  void start_scripts(std::chrono::milliseconds script_budget);
  void seed_scripts();

  static Vec3 gravity();
  // An empty physics world with the game's layers, solved on the threads the game asked for.
  std::unique_ptr<PhysicsWorld> new_physics_world() const;
  // A physics world of its own for the scene in place, with a body for every object that asks for one.
  void make_bodies();
  // What follows from the scene's bodies being in place: its water, its navigation grid.
  void settle_world();
  // The number the next scene is shown under: no two scenes, loaded or abandoned, share one.
  int reserve_generation() { return ++last_generation_; }

  // Makes a scene that was loaded the one that runs, under `name`, all at once.
  void switch_to(const std::string& name, SceneDesc desc);
  // Makes a scene that was made ready the one that runs: its scripts start, in this frame.
  void switch_to(SceneActivation& incoming);
  // Puts a scene made ready, with its bodies, in place of the running one.
  void install_world(SceneActivation& incoming);
  void start_effects_over();
  void place_spawned(ObjectId id, const std::optional<Transform>& world);
  // Names, places and parents a new copy as its request says, before its bodies and scripts.
  void shape_spawned(ObjectId id, const SpawnRequest& request);

  // The parts of a frame, in the order frame() runs them.
  void prepare_frame();
  void read_input();
  // The key or button a capture caught, to the block waiting for it (Input.capture_next).
  void hand_on_capture();
  InputSource& input_source();
  void poll_network();
  // The answers of the game's web requests that came, each to the block waiting for it.
  void answer_requests();
  // Whether the game is one the neighbours looking for a game are told of: hosted on this
  // machine's own port, and not as a room on a relay.
  bool found_by_neighbours() const;
  bool captures_cursor() const;
  // What the scripts know of the presenter's sizes: the screen (UI.width, UI.height), the world's picture.
  void read_surface_sizes();
  void follow_presenter();
  void advance_game(float frame_seconds);
  // Fixed steps to run this frame, with the game's time scaled by `scale`.
  int fixed_steps_due(float frame_seconds, float scale);
  void update_frame(float delta);
  // Moves each character by how far its clips moved their root (Animator root motion): a
  // character controller goes there through the physics, sliding along walls; anything else is
  // moved there.
  void apply_root_motion();
  void undo_bone_turns();
  void forget_bone_turns();  // (for a new scene)
  void turn_bones(float delta);
  void place_as_drawn();
  void put_back_as_stepped();
  void take_driven_bones();
  Transform local_in_pose(ObjectId bone) const;
  // Looks for what is under the feet of each character that plants them (Animator#plant_feet).
  void find_ground_for_feet(float delta);
  Footing footing_of(ObjectId character, ObjectId hips, const PlantOptions& options) const;
  std::optional<GroundSpot> ground_below(Vec3 from, float reach, const QueryFilter& filter) const;
  std::optional<Transform> drawn_place(ObjectHandle object) const;
  bool stands(ObjectId body) const;
  float sole_height(ObjectId character, ObjectId body, const PlantOptions& options) const;
  // Where a frame draws an object (see RenderPoses::drawn), on a limb that reaches too.
  Transform drawn_transform(ObjectId id);
  // The frame's pose before the scripts run: the clips moved on, heads turned, root motion taken
  // and the hit boxes where their bones are.
  void pose_by_clips(float delta);
  // Puts the bodies of the hit boxes where their bones are now, at once: a ray cast in this frame's
  // scripts meets the pose this frame shows, not the one of the last physics step. A box whose
  // bone was scaled gets a body of its new size.
  void snap_hitboxes();
  void snap_hitbox(HitboxBody& hitbox);
  void rebuild_body(ObjectId id);
  void rebuild_scaled(ObjectId id);
  bool remade_when_scaled(ObjectId id);
  bool jointed(ObjectId id) const;
  void move_by(ObjectId object, const RootMotion& motion);
  // Hands the moments the characters' clips went past to the scripts listening (animation.on).
  void hand_on_animation_events();
  void switch_scene_if_asked();
  bool is_loading_scene() const;
  // Whether the world is frozen: a level loading, or held until every machine has it (Network).
  bool frozen() const { return is_loading_scene() || context_.level_held; }
  bool deterministic_scene_load() const;
  void advance_or_loading(float frame_seconds);
  void advance_and_send(float frame_seconds);
  // Puts the sound listener where the main camera is, moving as it moved since the last frame
  // (Audio.follow_camera).
  void move_ears_with_camera(float frame_seconds);
  Vec3 ears_velocity(ObjectId camera, Vec3 now, float frame_seconds) const;
  void request_scene(const std::string& name);
  void begin_scene_load(const std::string& name);
  void cancel_scene_load();
  void poll_scene_load();
  // Says how far the background load has come now (Game.loading_progress); it never goes back.
  void track_load_progress();
  float load_progress_now() const;
  void finish_scene_load(LoadResult loaded);
  void fail_scene_load(const std::string& name, std::string error);
  // This frame's share of making the scene read ready (see SceneActivation).
  void advance_activation();
  void complete_activation();
  void drop_activation();
  // Pictures decoded in the background are dropped once the presenter had them, and so are the
  // files' bytes of the pictures the graphics card holds by now.
  void forget_pictures_on_card();
  void forget_decoded_pictures();

  void fixed_step(float dt);
  // A fixed step's parts: its scripts and its inputs, before the world steps; then where the
  // bodies went and the contacts, once it has.
  void prepare_fixed_step(float dt);
  void finish_fixed_step(float dt);
  // How far into the next fixed step the frame being drawn is (0 to 1): the share of the way from
  // a body's pose before the last step to its pose after it that it is drawn at. A run that takes
  // a whole step a frame, or whose step is still on the physics thread, draws the step's pose (1).
  float drawn_share() const;
  double drawn_seconds() const;
  bool draws_last_step() const;
  // Whether the fixed clock decides how many steps a frame takes: on real time, or in a fixed-step
  // run told how long its frames are (ScriptContext::fixed_frame_seconds).
  bool paced_by_clock() const;
  // How much game time a frame of `frame_seconds` is.
  float frame_length(float frame_seconds) const;
  void hand_to_presenter();
  // The fixed steps a frame owes: the last one only prepared when the steps overlap the drawing.
  void run_fixed_steps(int steps);
  // Whether the world's steps overlap the drawing (more than one thread solves them).
  bool overlaps_physics() const { return overlapped_ != nullptr; }
  // Starts the step prepared this frame on the physics thread.
  void begin_prepared_step();
  // The sync point: waits for the step under way, then finishes it. Nothing when none is.
  void settle_physics();
  // How many threads solve the physics: the options', or game.json's; one for a server's room.
  int chosen_physics_threads(const GameSettings& settings) const;
  // Puts `world` in place of the physics world, and forgets the step the old one had under way.
  void adopt_physics(std::unique_ptr<PhysicsWorld> world);
  // Before a physics step: the water notes bodies that appeared or jumped, the bodies take the poses
  // scripts gave them, and the water holds up what floats (its forces turn the bodies about where
  // they are now, not where they were before a script moved them).
  void push_poses_and_float();
  // The water of a world just made, and the bodies in it: found at once, so its scripts' first calls
  // and a game that starts paused (no fixed step yet) see it.
  void find_water();
  // Whether a contact is between two objects that are both still there to hear of it.
  bool both_alive(const ContactEvent& event) const;
  void process_destroyed();

  EngineOptions options_;
  std::filesystem::path images_dir_;
  std::unique_ptr<Presenter> own_presenter_;  // the nobody that shows a game given no presenter
  Presenter* presenter_ = nullptr;
  std::shared_ptr<SceneLoad> scene_load_;
  std::unique_ptr<SceneActivation> activation_;  // the scene read, while it is made ready
  SceneDesc scene_desc_;
  std::map<std::string, prefabs::Source> runtime_prefabs_;
  std::uint64_t runtime_prefab_bytes_ = 0;
  Scene scene_;
  std::unique_ptr<PhysicsWorld> physics_;
  // game.json's: every scene's physics world holds as many bodies.
  std::uint32_t max_bodies_ = kDefaultMaxBodies;
  CollisionLayers collision_layers_;  // game.json's: every scene's physics world has them
  Navigation navigation_;             // where characters walk in the running scene
  // How many threads solve the physics (game.json's, or the options'); and, with more than one:
  int physics_threads_ = config::kDefaultPhysicsThreads;
  OverlappedPhysicsWorld* overlapped_ = nullptr;  // physics_, whose steps overlap the drawing
  bool step_prepared_ = false;                    // this frame's last step, whose scripts ran
  bool step_in_flight_ = false;                   // begun on the physics thread, not finished
  InputState input_;
  ScriptedInputSource scripted_input_;
  std::filesystem::path bindings_file_;  // empty: the players' bindings are kept nowhere
  bool bindings_changed_ = false;        // by a script, since they were last kept
  std::string kept_bindings_;            // what the file holds, as last read or written
  ScriptContext context_;
  std::unique_ptr<ScriptHost> scripts_;
  std::unique_ptr<AudioSystem> owned_audio_;
  std::unique_ptr<SaveStore> save_;
  SaveSlots save_slots_;
  float pending_steps_ = 0.0f;  // fixed steps owed while Time.scale slows a fixed-step run
  int scene_generation_ = kFirstSceneGeneration;
  int last_generation_ = kFirstSceneGeneration;  // the last one reserved
  AnimationPlayer animations_;
  HeadAims head_aims_;
  LimbReaches limb_reaches_;
  FootPlants foot_plants_;
  // While the scene is as a frame draws it (place_as_drawn): what to put back.
  LimbReaches kept_reaches_;
  std::vector<std::pair<ObjectId, Quat>> kept_rotations_;
  // Where move_ears_with_camera put the listener last frame, on which camera.
  struct EarsWere {
    ObjectId camera = kNoObject;
    Vec3 position;
  };
  std::optional<EarsWere> ears_;
  ParticleSystem particles_;
  ParticleEmitters particle_emitters_;
  std::set<ObjectHandle> kept_scale_told_;  // jointed objects told once their colliders keep their size
  std::vector<HitboxBody> hitboxes_;        // hit boxes with bodies (note_hitboxes), while they last
  DecalSystem decals_;
  WaterInteractions water_;
  std::vector<ControlCircle> controls_;  // the touch controls of the frame being shown
  net::NetworkSession network_;
  net::LanDiscovery discovery_;
  net::HttpClient http_;  // (its requests still on their way are given up with the engine)
  FixedClock clock_;
  LagHistory lag_;            // on the host: where the objects the network keeps in step were shown (Physics.rewind)
  RenderPoses render_poses_;  // where the bodies the physics moves are drawn, between two steps
  DebugDrawBuffer debug_draw_;
  FrameProfiler profiler_;
  Stopwatch network_watch_;  // the real time between the network's polls
  // The player's volume their settings last set (a multiplier of the game's own master volume):
  // only a change of it is passed on.
  float players_volume_ = kPlayersFullVolume;
  GroupVolumes players_group_volumes_ = kFullGroupVolumes;
};

}  // namespace redgem
