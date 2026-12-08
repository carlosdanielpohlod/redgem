// The game's scripts, and the behaviours made of the classes they define.

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/proc.h>
#include <mruby/variable.h>
#include <optional>
#include <utility>

#include "core/game_files.hpp"
#include "core/safe_path.hpp"
#include "scene/props.hpp"
#include "script/script_host.hpp"
#include "script/script_naming.hpp"
#include "script/ruby_classes.hpp"

namespace redgem {

namespace {

constexpr const char* kSceneScriptClass = "SceneScript";  // what a scene's setup script inherits from
constexpr const char* kRunSceneScriptEntry = "__run";
constexpr const char* kSceneryEntry = "__scenery";  // the editor's: the scene script's scenery alone
constexpr const char* kLaysSceneryEntry = "__lays_scenery?";

std::string object_called(const std::string& name) { return "object '" + name + "'"; }

// What an engine module's name may hold: a module (Network) or a class with class methods (Perception).
bool is_module_or_class(mrb_value constant) {
  return mrb_type(constant) == MRB_TT_MODULE || mrb_type(constant) == MRB_TT_CLASS;
}

}  // namespace

void ScriptHost::attach_scripts() {
  for (const ObjectId id : context_.scene->alive_ids()) attach_object(id);
}

void ScriptHost::attach_object(ObjectId id) {
  if (context_.scene->is_prefab(id)) return;  // templates stay inert until spawned
  const auto scripts = get_string(context_.scene->at(id).props, props::kScript);
  if (!scripts) return;
  for (const std::string& script : split_script_list(*scripts)) attach(id, script);
}

// The name comes from the scene's file: it is a script of the game's own folder (reached through
// no link, as in a built game) or nothing.
bool ScriptHost::in_scripts_folder(const std::string& script) {
  if (!safe_asset_name(script)) {
    report_error("loading a script", "the name '" + printable(script) + "' reaches outside the scripts folder");
    return false;
  }
  return !through_link(scripts_dir_, script);
}

bool ScriptHost::has_script(const std::string& script) const { return game_files::is_file(scripts_dir_ / script); }

bool ScriptHost::require_script(const std::string& script) {
  if (loaded_scripts_.count(script) != 0) return true;
  if (!in_scripts_folder(script)) return false;
  // A script that uses its own class before defining it would otherwise load itself forever.
  if (!loading_scripts_.insert(script).second) return false;
  const std::filesystem::path path = scripts_dir_ / script;
  const RubyResult result = load_file(path);
  loading_scripts_.erase(script);
  if (!result.ok) {
    report_error("loading " + path.string(), result.error);
    return false;
  }
  loaded_scripts_.insert(script);
  return true;
}

RClass* ScriptHost::class_named(const std::string& name) { return ruby_classes::root_class(vm_.state(), name.c_str()); }

mrb_value ScriptHost::module_named(const char* name) {
  mrb_state* mrb = vm_.state();
  if (!mrb_class_defined(mrb, name)) return mrb_nil_value();
  const mrb_value constant = mrb_const_get(mrb, mrb_obj_value(mrb->object_class), mrb_intern_cstr(mrb, name));
  return is_module_or_class(constant) ? constant : mrb_nil_value();
}

bool ScriptHost::defines_its_class(const std::string& script, const std::string& class_name, const std::string& where) {
  if (class_named(class_name) != nullptr) return true;
  report_error(where, script + " does not define class " + class_name);
  return false;
}

void ScriptHost::attach(ObjectId object, const std::string& script) {
  const std::string& object_name = context_.scene->at(object).name;
  if (!require_script(script)) return;
  const std::string class_name = class_name_for_script(script);
  if (!defines_its_class(script, class_name, object_called(object_name))) return;
  instantiate(object, class_named(class_name), class_name);
}

bool ScriptHost::is_behaviour_class(RClass* klass) { return inherits_class(klass, class_named(kBehaviourClass)); }

bool ScriptHost::overrides(RClass* klass, const char* method) {
  mrb_state* mrb = vm_.state();
  RClass* owner = klass;  // becomes the class (or included module) the method is found in
  const mrb_method_t found = mrb_method_search_vm(mrb, &owner, vm_.symbol(method));
  return !MRB_METHOD_UNDEF_P(found) && owner != class_named(kBehaviourClass);
}

mrb_value ScriptHost::not_created(const std::string& where, const std::string& error) {
  report_error(where, error);
  return mrb_nil_value();
}

mrb_value ScriptHost::instantiate(ObjectId object, RClass* klass, const std::string& class_name) {
  const std::string& object_name = context_.scene->at(object).name;
  if (!is_behaviour_class(klass)) {
    return not_created(object_called(object_name), class_name + " must inherit from Behaviour");
  }
  const RubyResult instance = vm_.call(mrb_obj_value(klass), "new");
  if (!instance.ok) return not_created(class_name + ".new on '" + object_name + "'", instance.error);
  const RubyResult attached = vm_.call(instance.value, "__attach", {object_value(object)});
  if (!attached.ok) return not_created(class_name + "#__attach", attached.error);
  root_behaviour(object, instance.value);
  behaviours_by_object_[object].push_back(behaviours_.size());
  BehaviourSlot slot{context_.scene->handle(object), instance.value, class_name};
  slot.fixed_updates = overrides(klass, "fixed_update");
  behaviours_.push_back(std::move(slot));
  return instance.value;
}

mrb_value ScriptHost::add_behaviour(ObjectId object, mrb_value klass) {
  const bool is_class = mrb_class_p(klass);
  if (!is_class) {
    return not_created(object_called(context_.scene->at(object).name), "add_component needs a Behaviour class");
  }
  return instantiate(object, mrb_class_ptr(klass), mrb_class_name(vm_.state(), mrb_class_ptr(klass)));
}

bool ScriptHost::require_class(const std::string& class_name) {
  const std::string script = script_for_class_name(class_name);
  const bool loaded = has_script(script) && require_script(script);
  if (!loaded) return false;
  return mrb_class_defined(vm_.state(), class_name.c_str());
}

void ScriptHost::run_scene_script(const std::string& scene_name) {
  run_scene_entry(scene_name, kRunSceneScriptEntry, "#setup");
}

void ScriptHost::run_scenery(const std::string& scene_name) { run_scene_entry(scene_name, kSceneryEntry, "#scenery"); }

bool ScriptHost::scene_script_lays_scenery(const std::string& scene_name) {
  const std::optional<SceneCall> asked = call_scene_entry(scene_name, kLaysSceneryEntry);
  return asked && asked->result.ok && mrb_test(asked->result.value);
}

// SceneScript's `entry`, given the scene script's class (`what`: which of its methods failed).
void ScriptHost::run_scene_entry(const std::string& scene_name, const char* entry, const char* what) {
  const std::optional<SceneCall> ran = call_scene_entry(scene_name, entry);
  if (ran && !ran->result.ok) report_error(ran->class_name + what, ran->result.error);
}

// Nothing when the scene has no script, or one that cannot be run (what is wrong is reported).
std::optional<ScriptHost::SceneCall> ScriptHost::call_scene_entry(const std::string& scene_name, const char* entry) {
  mrb_state* mrb = vm_.state();
  const std::string script = scene_script_for(scene_name);
  const bool loaded = has_script(script) && require_script(script);
  if (!loaded) return std::nullopt;
  const std::string class_name = class_name_for_script(script);
  if (!defines_its_class(script, class_name, "scene '" + scene_name + "'")) return std::nullopt;
  RClass* scene_script = class_named(kSceneScriptClass);
  if (scene_script == nullptr) return std::nullopt;  // a script replaced the engine's own: nothing runs with it
  const int arena = mrb_gc_arena_save(mrb);
  RubyResult result = vm_.call(mrb_obj_value(scene_script), entry, {mrb_obj_value(class_named(class_name))});
  mrb_gc_arena_restore(mrb, arena);
  return SceneCall{class_name, std::move(result)};
}

}  // namespace redgem
