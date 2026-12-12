#pragma once

#include <mruby.h>

#include <filesystem>
#include <set>
#include <map>
#include <optional>
#include <unordered_map>
#include <string>
#include <string_view>
#include <vector>

#include "net/http/http_client.hpp"
#include "net/network_session.hpp"
#include "physics/physics_world.hpp"
#include "scene/animation/animation_event.hpp"
#include "script/engine_constants.hpp"
#include "script/game_locales.hpp"
#include "script/npc_settings.hpp"
#include "script/ruby_vm.hpp"
#include "script/script_reload.hpp"
#include "script/script_context.hpp"

namespace redgem {

bool is_ruby_prelude_source(std::string_view source);

// Runs the Ruby side of the game: loads scripts, instantiates behaviours and calls their callbacks.
// Implemented in parts:
//   script_host.cpp            the interpreter, its prelude, the objects as Ruby sees them
//   script_host_scripts.cpp    loading the game's scripts and making behaviours of their classes
//   script_host_callbacks.cpp  calling the behaviours: start, update, contacts, destruction
//   script_host_network.cpp    handing network events to Ruby
//   script_host_http.cpp       handing the answers of web requests to Ruby
class ScriptHost {
 public:
  ScriptHost(ScriptContext& context, std::filesystem::path scripts_dir, bool live_reload = false);
  ScriptHost(const ScriptHost&) = delete;
  ScriptHost& operator=(const ScriptHost&) = delete;

  // Instantiates the behaviours declared by the `script` property of every alive object.
  void attach_scripts();
  // Same, for one object (e.g. one just spawned).
  void attach_object(ObjectId id);
  // Adds a behaviour of a Ruby class to an object from code (GameObject#add_component). Returns
  // the instance, or nil after reporting why it could not be created.
  mrb_value add_behaviour(ObjectId object, mrb_value klass);
  // Loads the script a class should be defined in ("CameraFollow" -> camera_follow.rb), if the
  // game has it. Returns whether the class exists afterwards.
  bool require_class(const std::string& class_name);
  // Runs the scene's setup script (scripts/<scene>_scene.rb), if the game has one.
  void run_scene_script(const std::string& scene_name);
  // Runs only that script's `scenery` (SceneScript#scenery), for the editor before Play.
  void run_scenery(const std::string& scene_name);
  // Whether that script's class has a scenery of its own (and so there is something to lay).
  bool scene_script_lays_scenery(const std::string& scene_name);
  // Forgets every behaviour and object wrapper before a new scene is loaded (Ruby state survives).
  void reset_scene();
  // Calls start on behaviours that did not start yet (before their first update).
  void start_pending();
  void fixed_update(float dt);
  void update(float dt);
  void draw_loading(float unscaled_delta);
  // A frame of the network game's level change, while the world is held for it (Network.__level_tick).
  void wait_for_level(float unscaled_delta);
  void begin_loading_screen() { loading_screen_failed_ = false; }
  void dispatch(const ContactEvent& event);
  // Hands something that happened on the network to the scripts listening for it (Network.on...).
  void dispatch(const net::NetworkEvent& event);
  // Hands the answer of a web request to the block waiting for it (HTTP).
  void dispatch(const net::HttpResult& result);
  // Hands a moment a character's clip went past to the block waiting for it (Animator#on).
  void dispatch(const AnimationEvent& event);
  // Hands the key or button a capture caught to the block waiting for it (Input.capture_next).
  void dispatch(const CapturedBinding& caught);
  // Tells Ruby's own bookkeeping (Network handlers, the blocks of HTTP requests) that the scene's
  // objects are gone.
  void scene_was_reset();
  // Runs on_destroy on the object's behaviours (they stay attached until detach()).
  void on_destroyed(ObjectId object);
  // Calls one of the callbacks scripts raise themselves (Interaction's on_interact...) with one
  // argument on the object's running behaviours, as the engine calls its own: one that fails is
  // disabled and reported, and the others still hear of it.
  void notify(ObjectId object, const std::string& method, mrb_value argument);
  // Forgets the object's behaviours and its Ruby GameObject, which from then on stands for nothing.
  void detach(ObjectId object);

  // Runs code (a scene script, a console line). Code that set one of the engine's constants to
  // something else fails, the constants put back (see EngineConstants); a game file loaded with
  // load_file too.
  RubyResult eval(const std::string& code, const std::string& file_name);
  // Editor-only source polling; no watching or source hashing unless explicitly enabled.
  std::size_t reload_scripts(bool retry = false);
  RubyResult load_file(const std::filesystem::path& path);

  // Cached Ruby GameObject wrapper for a scene object (stable identity).
  mrb_value object_value(ObjectId object);
  // The settings of the NPC parts the scripts gave an object (its Interactable, Perception,
  // Schedule and NavAgent), for the editor's Scene view; none for an object without them, or
  // whose parts' settings are wrong (script_host_gizmos.cpp).
  NpcSettings npc_settings(ObjectId object);

  ScriptContext& context() { return context_; }
  // The game's own translations (I18n), read from its locales folder as the host starts; none for
  // scripts that are not a game's.
  const GameLocales& locales() const { return locales_; }
  // The folder of the game whose scripts these are (that holds its scripts folder).
  std::filesystem::path game_dir() const { return scripts_dir_.parent_path(); }
  // The language the scripts' texts are shown in (I18n.locale), as a game's file or a script
  // names it: of the game's languages, the one that best serves the user's, else the engine's
  // (see core/translations.hpp), until a script picks another. Each host has its own, so each
  // room of a server keeps the one its game picked.
  const std::string& locale() const { return locale_; }
  void set_locale(std::string locale) { locale_ = std::move(locale); }
  RubyVm& vm() { return vm_; }
  int error_count() const { return error_count_; }

  // Logs a Ruby error and counts it (error_count() says how many there were).
  void report_error(const std::string& where, const std::string& error);

 private:
  struct BehaviourSlot {
    ObjectHandle object;
    mrb_value instance = mrb_nil_value();
    std::string class_name;
    bool started = false;
    bool enabled = true;
    bool start_failed = false;
    // Whether its class has a fixed_update of its own: Behaviour's does nothing, and calling it on
    // every behaviour every physics step would cost a protected Ruby call each for nothing.
    bool fixed_updates = true;

    // Whether its callbacks are still called: it started, and no error of its own disabled it.
    bool active() const { return started && enabled; }
  };

  void remember_source(const std::filesystem::path& path, const std::string& code);
  void record_source(const std::filesystem::path& path, const std::string& source, std::string& name);
  void disable_reload_source(const std::string& name, const char* error);
  bool reload_script(const std::string& script, bool retry);
  bool apply_reload(const std::string& script, RClass* klass, const std::string& source);
  bool reload_unreadable(const std::string& script);
  bool reload_failed(const std::string& script, const std::string& error);
  void refresh_reloaded(RClass* klass);
  bool live_reload_ = false;
  std::map<std::string, ReloadSource> reload_sources_;
  std::string reload_cursor_;
  bool loading_screen_failed_ = false;
  void load_prelude();
  void prepare_reload_tracking();
  RubyResult load_source(const std::filesystem::path& path);
  // A new Ruby GameObject for an object; stands_for says whether one still stands for it.
  mrb_value new_wrapper(const GameObject& object);
  bool stands_for(mrb_value wrapper, const GameObject& object);
  void set_variable(mrb_value object, const char* name, mrb_value value);
  // Makes the Ruby values the host keeps for itself (the GameObject wrappers by id, the behaviour
  // instances) and roots them from C++, where no script can reach them to let them go.
  void start_roots();
  // Keeps a behaviour instance alive for as long as its object is there, and lets go of them.
  void root_behaviour(ObjectId object, mrb_value instance);
  void unroot_behaviours(ObjectId object);
  // Forgets a destroyed object's behaviours: their slots go, the others move down (detach).
  void drop_behaviours(ObjectId object);

  // Scripts and the behaviours made of their classes.
  void attach(ObjectId object, const std::string& script);
  mrb_value instantiate(ObjectId object, RClass* klass, const std::string& class_name);
  bool require_script(const std::string& script);
  // Whether the game has a script of that name.
  bool has_script(const std::string& script) const;
  // Whether a script's name stays inside the game's scripts folder (an error is reported when not).
  bool in_scripts_folder(const std::string& script);
  // Whether a loaded script defined the class named after it (an error is reported, as one of
  // `where`, when not).
  bool defines_its_class(const std::string& script, const std::string& class_name, const std::string& where);
  void run_scene_entry(const std::string& scene_name, const char* entry, const char* what);
  // What a call of SceneScript's on a scene script's class gave.
  struct SceneCall {
    std::string class_name;
    RubyResult result;
  };
  std::optional<SceneCall> call_scene_entry(const std::string& scene_name, const char* entry);
  // The class a top-level constant names, or nullptr when there is none or the constant is not a
  // class (a script may set `Player = 5`): asking mruby for it then raises where nothing catches it.
  RClass* class_named(const std::string& name);
  // The engine's module or class of that name (Network, Perception), or nil when a script set the name to
  // something else: calling a method on nil is then an error the call reports, not an abort.
  mrb_value module_named(const char* name);
  // Whether a Ruby class is Behaviour or inherits from it.
  bool is_behaviour_class(RClass* klass);
  // Whether a behaviour class, or a module it includes, defines `method` rather than Behaviour.
  bool overrides(RClass* klass, const char* method);
  // Reports why a behaviour could not be created; returns nil, which stands for it.
  mrb_value not_created(const std::string& where, const std::string& error);

  // Calling the behaviours.
  void invoke(std::size_t index, const char* method, std::initializer_list<mrb_value> args);
  // Calls the contact's callbacks on the behaviours of both objects it concerns.
  void notify_contact(const ContactEvent& event);
  void invoke_on_object(ObjectId object, const char* method, std::initializer_list<mrb_value> args);
  // Calls `entry` with the frame's seconds on every behaviour that is running (and, for
  // fixed_update, has one of its own).
  void update_running(const char* entry, float dt, bool fixed);
  // Dialogue.__update: the line being spoken goes on as its clip ends.
  void update_dialogue(float dt);
  // Enabled, on an object that is still there.
  bool runnable(const BehaviourSlot& slot) const;
  // A copy of where the object's behaviours are: callbacks may attach more while it is walked.
  std::vector<std::size_t> behaviours_of(ObjectId object) const;
  void index_behaviours();
  // Runnable and started: its callbacks are called.
  bool running(const BehaviourSlot& slot) const;
  void disable_failed(std::size_t index, const char* method, const std::string& error);
  // Stops the characters the behaviour `walker` (its Ruby object) last told to walk: it no longer
  // runs, and character.move is kept until set again.
  void stop_walked_by(const void* walker);
  // The result of running a script's code, failed if the code set the engine's constants.
  RubyResult guarded(const RubyResult& result);
  // Puts back the engine's constants a method set while behaviours ran, reported as their error.
  void restore_engine_constants();

  ScriptContext& context_;
  std::filesystem::path scripts_dir_;
  GameLocales locales_;
  std::string locale_;
  RubyVm vm_;
  EngineConstants engine_constants_;  // remembered once the bindings and the prelude are in
  mrb_value objects_cache_ = mrb_nil_value();
  // Every instance in behaviours_, in an Array by object id: what keeps them alive while C++
  // still calls them, whatever a script does to the GameObject's own list of them.
  mrb_value behaviour_roots_ = mrb_nil_value();
  std::vector<BehaviourSlot> behaviours_;
  // Where each object's behaviours are in behaviours_, in the order they were attached: what a
  // contact, on_destroy and detach look up instead of walking every behaviour of the scene.
  std::unordered_map<ObjectId, std::vector<std::size_t>> behaviours_by_object_;
  std::set<std::string> loaded_scripts_;
  std::set<std::string> loading_scripts_;
  int error_count_ = 0;
};

ScriptHost& script_host(mrb_state* mrb);

}  // namespace redgem
