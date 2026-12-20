#pragma once

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "core/config.hpp"
#include "input/input.hpp"
#include "net/secure/server_pins.hpp"
#include "physics/physics_world.hpp"
#include "render/auto_exposure.hpp"
#include "render/material_emission.hpp"
#include "render/display_settings.hpp"
#include "render/hud.hpp"
#include "render/ui_scale.hpp"
#include "script/script_config.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/water_geometry.hpp"

namespace redgem {

class SaveStore;
namespace net {
class NetworkSession;
class LanDiscovery;
class HttpClient;
}  // namespace net
class AnimationPlayer;
class HeadAims;
class FootPlants;
class LimbReaches;
class ParticleSystem;
class DecalSystem;
class ParticleEmitters;
class Navigation;

// What a script changed on a transform; physics reacts differently to each.
enum class TransformWrite { Position, Rotation, Scale };

// What Scene.spawn asks for. More may come: each field has a default that changes nothing.
struct SpawnRequest {
  ObjectId source = kNoObject;     // the object copied
  std::optional<Transform> world;  // where the copy goes in the world; nullopt: where its source is
  // Whether the copy gets physics bodies (a copy that only shows where something is on another
  // machine must not push things around here).
  bool physics = true;
  std::string name;             // what the copy is called; empty: its source's name
  ObjectId parent = kNoObject;  // the object it goes under, keeping its place in the world
};

struct TimeInfo {
  float delta = 0.0f;
  float fixed_delta = 0.0f;
  double elapsed = 0.0;
  long long frame = 0;
  // How fast game time runs (Time.scale): 0 pauses the game, 1 is normal. Menus keep working
  // while paused: behaviours are still updated, with a delta of 0.
  float scale = 1.0f;
  // The frame's seconds whatever the scale (Time.unscaled_delta): what moves while the game is
  // paused or slowed, such as an orbit the player turns, goes by it.
  float unscaled_delta = 0.0f;
};

// A joint an object of the scene came with (its Joint component), as GameObject#joint finds it.
struct SceneJoint {
  JointId id = kNoJoint;
  JointKind kind = JointKind::Fixed;
  ObjectHandle other;  // kNoHandle: the world
};
using SceneJoints = std::map<ObjectHandle, SceneJoint>;  // by the object it holds

// Everything the Ruby bindings are allowed to touch. Owned by the engine.
class FrameProfiler;
class DebugDrawBuffer;

struct ScriptContext {
  DebugDrawBuffer* debug_draw = nullptr;  // absent without a presenter; local frame commands only
  FrameProfiler* profiler = nullptr;      // borrowed from the engine; absent in standalone interpreters
  bool stats_visible = false;
  // Where Debug.export_script_profile writes; empty when there is nowhere to.
  std::filesystem::path script_profile_file;
  std::function<nlohmann::json(ObjectHandle)> capture_object_state;
  std::function<void(ObjectHandle, const nlohmann::json&)> restore_object_state;
  Scene* scene = nullptr;
  // Only a scene script's scenery runs, in the editor before Play (SceneScript#scenery): on a copy
  // of the scene, whose description it must not change. Scene.spawn and Scene.spawn_prefab give
  // nil, Grass.field places none, and what would change the description raises
  // (binding::refuse_in_scenery).
  bool scenery_only = false;
  // What the running scene is made of: its terrains' ground layers and weights (Terrain). Null
  // outside a running engine.
  SceneDesc* scene_desc = nullptr;
  PhysicsWorld* physics = nullptr;
  // The behaviour whose callback runs now (its Ruby object; null outside one), and the one that
  // last told each character to walk: when that one is disabled, the character stops.
  const void* running_behaviour = nullptr;
  std::map<ObjectId, const void*> character_walkers;
  SceneJoints scene_joints;  // made with the scene's bodies, and with those of what is spawned
  InputState* input = nullptr;
  TimeInfo time;
  std::vector<HudItem> hud;  // cleared by the engine every rendered frame
  // The size of what the game is drawn in: the window, or the editor's Scene view while playing.
  int screen_width = 0;
  int screen_height = 0;
  // The size the world's picture is drawn at, shown stretched over the screen as large as fits
  // (see Presenter::picture_size); 0 when it is the screen's own.
  int picture_width = 0;
  int picture_height = 0;
  // The screen the game's interface is laid out for (game.json's "ui"): UI's sizes are given for it
  // (see ui_scale_of). None outside a running game: a unit of the interface is a pixel.
  UiReference ui_reference;
  // Width of a text in pixels at a size (the font it is drawn with; estimated_text_width without one).
  std::function<int(const std::string&, int)> measure_text;
  std::string ui_font;  // selected game face or chain (render/font_chain.hpp); empty uses the built-in font
  // Where UI.image finds the game's pictures (its images/ folder), for UI.image_size; none outside a game.
  std::filesystem::path images_dir;
  // game.json's "menu" section, as its JSON text (empty without one): how GameMenu looks.
  std::string menu_settings;
  // Called when a player's bindings changed (Input.bind, unbind, reset_bindings), so that they are
  // kept for the next run; null when nobody keeps them.
  std::function<void()> on_bindings_changed;
  // Input.mouse_locked: the pointer is hidden and kept in the window (first-person cameras).
  bool mouse_locked = false;
  // Input.touch_controls: whether a touch screen shows its stick and buttons.
  bool touch_controls = true;
  // What the text fields drawn this frame ask of a touch screen's on-screen keyboard (UI.text_field),
  // said to the input as the next frame starts.
  TextInputRequest text_input;
  // UI.keyboard_visible?: whether an on-screen keyboard covers the bottom of the screen.
  bool keyboard_visible = false;
  // Camera.motion_blur: how much the picture streaks away from its center, 0 to 1.
  float motion_blur = 0.0f;
  // Camera.backdrop_blur: how much the whole picture is blurred, 0 to 1 (a menu's backdrop).
  float backdrop_blur = 0.0f;
  // Camera.auto_exposure and the others: what the game changes of the scene's auto exposure.
  AutoExposureOverrides auto_exposure;
  // Material.set_emission: the glow of the materials of each name, over what the scene's file says.
  EmissionOverrides material_emission;
  // How the player chose the game to be shown and heard (Settings): what is in use now.
  DisplaySettings display;
  // What puts a change of `display` into effect (the window, the renderer's quality, the volume),
  // keeps it for the game's next runs (false, with what went wrong, when it cannot), and lists the
  // window sizes the player may choose. Null outside a running engine: a change is only kept here.
  std::function<void(const DisplaySettings&)> apply_display;
  std::function<bool(const DisplaySettings&, std::string&)> save_display;
  std::function<std::vector<SurfaceSize>()> display_modes;
  // What the game keeps between runs (Save); null when there is nowhere to keep it.
  SaveStore* save = nullptr;
  std::string save_slot;
  std::function<void(const std::string&)> select_save_slot;
  std::function<std::vector<std::string>()> list_save_slots;
  // The scene's animation clips (Animation) and the particles flying around (Particles).
  AnimationPlayer* animations = nullptr;
  HeadAims* head_aims = nullptr;        // bones turned toward points (Animator#look_at)
  LimbReaches* limb_reaches = nullptr;  // hands and feet put on points (Animator#reach)
  FootPlants* foot_plants = nullptr;    // feet that find the ground (Animator#plant_feet)
  ParticleSystem* particles = nullptr;
  ParticleEmitters* particle_emitters = nullptr;
  // The marks laid on the scene's surfaces (Decals), cut from `scene_desc`. Null outside a running
  // engine.
  DecalSystem* decals = nullptr;
  // Where the characters a game moves can walk (Navigation), and what bakes the running scene's
  // grid now. Null outside a running engine.
  Navigation* navigation = nullptr;
  std::function<void()> bake_navigation;
  // Lag compensation (Physics.rewind, app/lag_history.hpp): what the engine does with the host's
  // history. Null outside a running engine; `rewind` gives nothing but on the host.
  struct LagCompensation {
    std::function<void(ObjectId)> track;
    std::function<void(ObjectId, double)> shown;
    std::function<std::optional<double>(double)> rewind;  // the time it went to
    std::function<void()> restore;
    double longest = 0.0;  // seconds a rewind goes back at most (game.json's network.max_rewind_ms)
  };
  LagCompensation lag;
  // The running scene's water surfaces, as the simulation last found them (Water). Null outside a
  // running engine.
  const std::vector<WaterSurface>* water = nullptr;
  bool renders_particles = false;  // emitters are local presentation, never simulated by a headless room
  // The multiplayer game this machine hosts or joined (Network).
  net::NetworkSession* network = nullptr;
  // Finding games on the local network, and being found (Network.search, Network.host).
  net::LanDiscovery* discovery = nullptr;
  // The game's web requests (HTTP).
  net::HttpClient* http = nullptr;
  // What the game is called (game.json): how a hosted game shows up to others unless named.
  std::string game_title;
  // The servers game.json knows by their fingerprints: a join that gives none checks these.
  std::vector<net::ServerPin> server_pins;
  // The poses a second NetworkSync sends of an object that says nothing itself (game.json's
  // "network": {"send_hz": N}): Network.send_hz.
  int send_hz = config::kDefaultSendHz;
  // Its version (game.json), for Game.version; empty when it gives none.
  std::string game_version;
  bool quit_requested = false;
  bool stop_recording_requested = false;  // Game.stop_recording: the video being recorded ends here
  // In a run that steps fixedly (EngineOptions::fixed_step), how much game time each frame is: 0
  // for a step a frame. A test sets it (SystemTest#frame_rate=) to play the game as a window
  // drawing that often would, steps and all, the same way every time.
  float fixed_frame_seconds = 0.0f;
  // Where an object is drawn this frame (app/render_poses.hpp): between its body's last two steps,
  // or the body's it rides on; where it is otherwise. Transform#render_position. Null: where it is.
  std::function<Transform(ObjectId)> drawn_transform;
  // Called when a script writes a transform, so physics can follow.
  std::function<void(ObjectId, TransformWrite)> on_transform_written;
  // Creates a live copy of an object (Scene.spawn); null outside a running engine.
  std::function<ObjectId(const SpawnRequest&)> spawn;
  std::function<ObjectId(const std::string&, const SpawnRequest&)> spawn_prefab;
  // Makes a new object of a node made in code (no mesh of its own), with its physics body, placed
  // and parented as the request says (Hitboxes.build); null outside a running engine.
  std::function<ObjectId(const NodeDesc&, const SpawnRequest&)> make_object;
  AudioSystem* audio = nullptr;
  // Whether the engine puts the sound listener where the main camera is, every frame (Audio.follow_camera).
  // A script that places the listener itself (Audio.listener) takes it over.
  bool listener_follows_camera = true;
  // Scene requests are collected at frame end; asynchronous reads keep the old world until ready.
  std::string scene_name;
  std::optional<std::string> requested_scene;
  bool scene_request_async = false;
  bool cancel_scene_load = false;
  std::string loading_scene;  // nonempty while the current world is frozen for a background read
  std::string loading_error;  // last failed read, retained until the next request
  // How far the background load has come, 0 to 1 (see load_progress.hpp); all of it once the last
  // one is done. Scripts see it while the loading screen is up (Game.loading_progress), 0 otherwise.
  float loading_progress = 0.0f;
  // The world is frozen as while loading, until every machine of a network game has the level it
  // changes to (Game.__hold, from Network's level change).
  bool level_held = false;
  std::function<bool(const std::string&)> scene_exists;
};

// Pixels a unit of the interface (UI) takes on the screen now, the player's scale included.
inline float ui_scale_of(const ScriptContext& ctx) {
  return ui_scale({ctx.screen_width, ctx.screen_height}, ctx.ui_reference, ctx.display.ui_scale);
}

// How wide a text of that size is taken to be when there is no font to measure it with.
inline int estimated_text_width(const std::string& text, int size) {
  return static_cast<int>(static_cast<float>(text.size()) * static_cast<float>(size) * config::kEstimatedLetterWidth);
}

}  // namespace redgem
