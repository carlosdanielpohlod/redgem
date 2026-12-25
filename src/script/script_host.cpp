#include "script/script_host.hpp"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/hash.h>
#include <mruby/variable.h>

#include <exception>

#include "core/config.hpp"
#include "core/files.hpp"
#include "core/log.hpp"
#include "core/language_names.hpp"
#include "core/translations.hpp"
#include "generated/ruby_prelude.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"

namespace redgem {

namespace {

constexpr const char* kBehavioursVariable = "@behaviours";  // a GameObject's behaviours, kept by the prelude

// The translations of the game whose scripts are in `scripts_dir`; none for scripts outside a
// game's scripts folder (a file of tests run with no game around it).
GameLocales locales_around(const std::filesystem::path& scripts_dir) {
  if (scripts_dir.filename() != config::kScriptsDirName) return {};
  return read_game_locales(scripts_dir.parent_path());
}

// The language a game's scripts start in: of the game's own, the one that best serves the user's
// (even if the engine has no texts in it, see core/language_names.hpp); else the one the engine
// shows its own texts in.
std::string starting_locale(const GameLocales& locales) {
  return best_language(translations::requested_language(), locales.languages).value_or(translations::language());
}

// The value, which ObjectSpace.each_object no longer finds: what the host keeps for itself must be
// out of scripts' reach, or one could empty it. (As mruby hides its own table of roots, gc.c.)
mrb_value hidden(mrb_value value) {
  mrb_obj_ptr(value)->c = nullptr;
  return value;
}

// A script can set a wrapper's serial to anything; only the number the host wrote stands for the object.
bool holds_serial(mrb_value serial, mrb_int wanted) { return mrb_integer_p(serial) && mrb_integer(serial) == wanted; }

}  // namespace

bool is_ruby_prelude_source(std::string_view source) {
  for (const auto& entry : generated::kPreludeSources) {
    if (source == entry.file_name) return true;
  }
  return false;
}

ScriptHost& script_host(mrb_state* mrb) { return *static_cast<RubyVm*>(mrb->ud)->host(); }

ScriptHost::ScriptHost(ScriptContext& context, std::filesystem::path scripts_dir, bool live_reload)
    : live_reload_(live_reload),
      context_(context),
      scripts_dir_(std::move(scripts_dir)),
      locales_(locales_around(scripts_dir_)),
      locale_(starting_locale(locales_)) {
  context_.character_walkers.clear();  // (the walkers of a host before are gone)
  mrb_state* mrb = vm_.state();
  vm_.set_host(this);
  start_roots();
  install_bindings(mrb);
  load_prelude();
  engine_constants_.remember(mrb);
  if (live_reload_) prepare_reload_tracking();
}

void ScriptHost::prepare_reload_tracking() {
  const auto result = vm_.enable_reload_tracking();
  live_reload_ = result.ok;
  if (!result.ok) report_error("preparing live reload", result.error);
}

void ScriptHost::load_prelude() {
  for (const auto& source : generated::kPreludeSources) {
    const RubyResult result = vm_.eval(source.code, source.file_name);
    if (!result.ok) report_error(std::string("prelude ") + source.file_name, result.error);
  }
}

void ScriptHost::report_error(const std::string& where, const std::string& error) {
  ++error_count_;
  log::error(where + ": " + error);
}

RubyResult ScriptHost::eval(const std::string& code, const std::string& file_name) {
  restore_engine_constants();  // (what ran before is not this code's doing)
  return guarded(vm_.eval(code, file_name));
}

RubyResult ScriptHost::guarded(const RubyResult& result) {
  const std::vector<std::string> restored = engine_constants_.restore(vm_.state());
  if (restored.empty()) return result;
  const std::string earlier = result.ok ? std::string() : "\n" + result.error;
  return {false, mrb_nil_value(), reassigned_constants_error(restored) + earlier};
}

void ScriptHost::restore_engine_constants() {
  const std::vector<std::string> restored = engine_constants_.restore(vm_.state());
  if (!restored.empty()) report_error("a behaviour", reassigned_constants_error(restored));
}

RubyResult ScriptHost::load_file(const std::filesystem::path& path) {
  try {
    return load_source(path);
  } catch (const std::exception& error) {
    return {false, mrb_nil_value(), "cannot load script: " + std::string(error.what())};
  }
}

// (A built game's scripts are read from its archive: see core/game_files.hpp.)
RubyResult ScriptHost::load_source(const std::filesystem::path& path) {
  std::string error;
  const std::optional<std::string> source = read_text_file(path, error);
  if (!source) {
    RubyResult result;
    result.ok = false;
    result.error = error;
    return result;
  }
  const std::string& code = *source;
  restore_engine_constants();  // (what ran before is not this file's doing)
  const auto result = guarded(vm_.eval(code, path.u8string()));
  if (result.ok) remember_source(path, code);
  return result;
}

mrb_value ScriptHost::object_value(ObjectId object) {
  if (object < 0) return mrb_nil_value();
  mrb_state* mrb = vm_.state();
  const mrb_value key = mrb_int_value(mrb, object);
  // (fetch, not get: a missing key asks nothing of the Hash class, which scripts can change.)
  mrb_value cached = mrb_hash_fetch(mrb, objects_cache_, key, mrb_nil_value());
  if (stands_for(cached, context_.scene->at(object))) return cached;
  mrb_value wrapper = new_wrapper(context_.scene->at(object));
  mrb_hash_set(mrb, objects_cache_, key, wrapper);
  return wrapper;
}

// (Each Ruby GameObject is made once for its object and kept in the cache until the object is
// destroyed; its behaviours are kept alive by behaviour_roots_.)
mrb_value ScriptHost::new_wrapper(const GameObject& object) {
  mrb_state* mrb = vm_.state();
  RClass* klass = class_named(binding::kGameObjectClass);
  if (klass == nullptr) return mrb_nil_value();  // a script replaced the class: no object can be shown to it
  mrb_value wrapper = mrb_obj_value(mrb_obj_alloc(mrb, MRB_TT_OBJECT, klass));
  set_variable(wrapper, binding::kIdVariable, mrb_int_value(mrb, object.id));
  set_variable(wrapper, binding::kSerialVariable, mrb_int_value(mrb, static_cast<mrb_int>(object.serial)));
  // Name and tag never change, so they stay readable once the object is gone.
  set_variable(wrapper, binding::kNameVariable, binding::text_value(mrb, object.name));
  set_variable(wrapper, binding::kTagVariable, binding::text_value(mrb, object.tag));
  set_variable(wrapper, kBehavioursVariable, mrb_ary_new(mrb));
  return wrapper;
}

void ScriptHost::set_variable(mrb_value object, const char* name, mrb_value value) {
  mrb_iv_set(vm_.state(), object, vm_.symbol(name), value);
}

bool ScriptHost::stands_for(mrb_value wrapper, const GameObject& object) {
  if (mrb_nil_p(wrapper)) return false;
  const mrb_value serial = mrb_iv_get(vm_.state(), wrapper, vm_.symbol(binding::kSerialVariable));
  return holds_serial(serial, static_cast<mrb_int>(object.serial));
}

void ScriptHost::reset_scene() {
  behaviours_.clear();
  behaviours_by_object_.clear();
  mrb_hash_clear(vm_.state(), objects_cache_);
  mrb_hash_clear(vm_.state(), behaviour_roots_);
}

void ScriptHost::start_roots() {
  mrb_state* mrb = vm_.state();
  // A Hash by id, not an Array: it holds only the objects scripts touched, whatever their ids,
  // where an Array has a largest size a big scene's ids go past.
  objects_cache_ = hidden(mrb_hash_new(mrb));
  behaviour_roots_ = hidden(mrb_hash_new(mrb));
  // Not in a global: a script could set that to nil and have the collector free what C++ uses.
  mrb_gc_register(mrb, objects_cache_);
  mrb_gc_register(mrb, behaviour_roots_);
}

void ScriptHost::root_behaviour(ObjectId object, mrb_value instance) {
  mrb_state* mrb = vm_.state();
  const mrb_value key = mrb_int_value(mrb, object);
  mrb_value kept = mrb_hash_fetch(mrb, behaviour_roots_, key, mrb_nil_value());
  if (mrb_nil_p(kept)) {
    kept = hidden(mrb_ary_new(mrb));
    mrb_hash_set(mrb, behaviour_roots_, key, kept);
  }
  mrb_ary_push(mrb, kept, instance);
}

void ScriptHost::unroot_behaviours(ObjectId object) {
  mrb_hash_delete_key(vm_.state(), behaviour_roots_, mrb_int_value(vm_.state(), object));
}

}  // namespace redgem
