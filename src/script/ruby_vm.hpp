#pragma once

#include <mruby.h>
#include <mruby/error.h>

#include <chrono>
#include <functional>
#include <initializer_list>
#include <string>
#include <memory>
#include <vector>

#include "script/ruby_reload.hpp"
#include "script/script_budget.hpp"
#include "script/script_sampler.hpp"
#include "script/symbol_cache.hpp"

namespace redgem {
class ReloadOwnership;
class ScriptHost;

struct RubyResult {
  bool ok = true;
  mrb_value value = mrb_nil_value();
  std::string error;  // class, message and backtrace when !ok
};

// Owns an mruby interpreter. Every entry point from C++ is protected: Ruby exceptions
// come back as RubyResult errors instead of aborting. With a budget set, a call that runs longer
// than it is ended with a ScriptTimeout error (see script/script_budget.hpp); a recursion too deep
// ends with mruby's own SystemStackError, long before the program's stack runs out.
class RubyVm {
 public:
  RubyVm();
  ~RubyVm();
  RubyVm(const RubyVm&) = delete;
  RubyVm& operator=(const RubyVm&) = delete;

  mrb_state* state() { return mrb_; }
  // The host that runs a game on this interpreter, if one does: the bindings reach it through
  // the interpreter (script_host()), whose auxiliary data is this RubyVm.
  void set_host(ScriptHost* host) { host_ = host; }
  ScriptHost* host() const { return host_; }

  RubyResult enable_reload_tracking();
  RubyResult eval(const std::string& code, const std::string& file_name);
  // Replaces one plain behaviour class while retaining its identity and instance fields.
  RubyResult reload_class(RClass* klass, const std::string& code, const std::string& file_name);
  // Compiles without running. On a syntax error, `error` says where ("line N: ...").
  RubyResult check_syntax(const std::string& code, const std::string& file_name);
  RubyResult call(mrb_value receiver, const char* method, std::initializer_list<mrb_value> args = {});
  RubyResult call(mrb_value receiver, const char* method, const std::vector<mrb_value>& args);
  // Calls a method with the arguments `make` returns, made inside the same protection as the
  // call: making Ruby values can fail too (no memory left for them, say), and that is then an
  // error like any other instead of the end of the program. For arguments made out of what came
  // from outside.
  using ArgumentsMaker = std::function<std::vector<mrb_value>(mrb_state*)>;
  RubyResult call_with(mrb_value receiver, const char* method, const ArgumentsMaker& make);

  // How long each call from C++ may run Ruby; zero (the default) for no limit.
  void set_budget(std::chrono::milliseconds budget);
  std::chrono::milliseconds budget() const { return budget_.limit(); }
  // For the engine's work known to be long, which pauses it (BudgetPause).
  ScriptBudget& budget_keeper() { return budget_; }
  // The scripts' sampling profiler: on while frame statistics are collected (Debug.profiling).
  // Turning it on starts a fresh profile; turned off it keeps what it found.
  void set_sampling(bool on);
  // Leaves the Ruby that runs out of the profile while held (what a tool evaluates between
  // frames is not the game's), keeping what it found; let go, sampling goes on if it is on.
  void hold_sampling(bool held);
  ScriptSampler& sampler() { return sampler_; }
  // The symbol of a name the engine uses again and again (see SymbolCache): a method it calls, an
  // instance variable its bindings read. On the interpreter's thread.
  mrb_sym symbol(const char* name) { return symbols_.of(name); }
  const SymbolCache& symbols() const { return symbols_; }

 private:
  RubyResult run_protected(mrb_protect_error_func* body, void* request);
  std::string describe_exception(mrb_value exception);
  void finish_reload_failure();
  RubyResult failed_result(mrb_value exception, bool evaluated_source);

  // (Before the interpreter, which keeps a pointer to them from its first instruction on.)
  ScriptSampler sampler_;
  ScriptBudget budget_;
  mrb_state* mrb_;
  ReloadHooks reload_hooks_{};
  std::unique_ptr<ReloadOwnership> reload_ownership_;
  SymbolCache symbols_;  // (after the interpreter it is for)
  ScriptHost* host_ = nullptr;
};

}  // namespace redgem
