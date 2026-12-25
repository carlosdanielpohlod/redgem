#include "script/ruby_vm.hpp"
#include "script/reload_shape.hpp"
#include "script/ruby_context.hpp"
#include "script/reload_ownership.hpp"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/compile.h>
#include <mruby/error.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdexcept>

namespace redgem {
namespace {

struct EvalRequest {
  const std::string* code = nullptr;
  const std::string* file_name = nullptr;
  bool compile_only = false;
  ReloadOwnership* ownership = nullptr;
};

// The arguments are borrowed from the caller for the length of the call: no copy is made, which
// matters because every behaviour is called this way several times a frame.
struct CallRequest {
  mrb_value receiver;
  const char* method = nullptr;
  const mrb_value* argv = nullptr;
  mrb_int argc = 0;
  SymbolCache* symbols = nullptr;
};

// Nested lazy loads checkpoint their enclosing source before tracking their own declarations.
class ReloadEvaluation {
 public:
  ReloadEvaluation(ReloadOwnership* owner, const std::string& file) : owner_(owner) {
    if (owner_) owner_->begin_eval(file);
  }
  ~ReloadEvaluation() {
    if (owner_) owner_->end_eval(completed_);
  }
  ReloadEvaluation(const ReloadEvaluation&) = delete;
  ReloadEvaluation& operator=(const ReloadEvaluation&) = delete;
  void complete() {
    if (owner_) owner_->complete_eval();
    completed_ = true;
  }

 private:
  ReloadOwnership* owner_;
  bool completed_ = false;
};

// Compiles the source, under the one compile lock (see script_compile_mutex): what it makes is
// run by the caller, outside the lock, so a room loading a slow level holds up no other room.
struct RProc* compile_source(mrb_state* mrb, const EvalRequest& request) {
  const std::lock_guard<std::recursive_mutex> compiling(script_compile_mutex());
  RubyContext context(mrb);
  mrbc_filename(mrb, context.get(), request.file_name->c_str());
  context->capture_errors = request.compile_only;  // report instead of printing to stderr
  mrb_parser_state* parser = mrb_parse_nstring(mrb, request.code->data(), request.code->size(), context.get());
  if (parser == nullptr) return nullptr;
  struct RProc* proc = parser->nerr == 0 ? mrb_generate_code(mrb, parser) : nullptr;
  mrb_parser_free(parser);
  return proc;
}

mrb_value evaluate_source(mrb_state* mrb, void* userdata) {
  const auto* request = static_cast<const EvalRequest*>(userdata);
  ReloadEvaluation evaluation(request->ownership, *request->file_name);
  struct RProc* proc = compile_source(mrb, *request);
  if (proc == nullptr && mrb->exc != nullptr) mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
  if (proc == nullptr) mrb_raise(mrb, E_RUNTIME_ERROR, "cannot compile the script");
  const mrb_value result = request->compile_only ? mrb_nil_value() : mrb_top_run(mrb, proc, mrb_top_self(mrb), 0);
  if (mrb->exc != nullptr) mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
  evaluation.complete();
  return result;
}

mrb_value run_eval(mrb_state* mrb, void* data) {
  try {
    return evaluate_source(mrb, data);
  } catch (const std::exception& problem) {
    mrb_raise(mrb, E_RUNTIME_ERROR, problem.what());
  }
  return mrb_nil_value();
}

struct ObservationRequest {
  ReloadOwnership* ownership = nullptr;
  bool initial = false;
};
mrb_value run_observation(mrb_state* mrb, void* data) {
  auto& request = *static_cast<ObservationRequest*>(data);
  try {
    if (request.initial)
      request.ownership->initialize();
    else
      request.ownership->observe_failure();
  } catch (const std::exception& error) {
    mrb_raise(mrb, E_RUNTIME_ERROR, error.what());
  }
  return mrb_nil_value();
}

mrb_value run_call(mrb_state* mrb, void* userdata) {
  const auto* request = static_cast<const CallRequest*>(userdata);
  const mrb_sym method = request->symbols->of(request->method);
  return mrb_funcall_argv(mrb, request->receiver, method, request->argc, request->argv);
}

struct MadeCallRequest {
  mrb_value receiver;
  const char* method = nullptr;
  const RubyVm::ArgumentsMaker* make = nullptr;
  SymbolCache* symbols = nullptr;
};

// The arguments, or nothing with `trouble` saying why. (Ruby's own errors are not caught here:
// they pass on to whoever protects the call. What C++ throws must not cross the interpreter.)
std::vector<mrb_value> made_arguments(mrb_state* mrb, const RubyVm::ArgumentsMaker& make, std::string& trouble) {
  try {
    return make(mrb);
  } catch (const std::exception& error) {
    trouble = std::string("cannot make the arguments: ") + error.what();
    return {};
  }
}

mrb_value run_made_call(mrb_state* mrb, void* userdata) {
  const auto* request = static_cast<const MadeCallRequest*>(userdata);
  std::string trouble;
  const std::vector<mrb_value> args = made_arguments(mrb, *request->make, trouble);
  if (!trouble.empty()) mrb_raise(mrb, E_RUNTIME_ERROR, trouble.c_str());
  const mrb_sym method = request->symbols->of(request->method);
  return mrb_funcall_argv(mrb, request->receiver, method, static_cast<mrb_int>(args.size()), args.data());
}

struct DescribeRequest {
  mrb_value exception;
  std::string* out = nullptr;
};

void append_backtrace(mrb_state* mrb, mrb_value exception, std::string& out) {
  const mrb_value backtrace = mrb_funcall(mrb, exception, "backtrace", 0);
  const bool listed = mrb_array_p(backtrace);
  if (!listed) return;
  for (mrb_int i = 0; i < RARRAY_LEN(backtrace); ++i) {
    out += "\n    from ";
    out += mrb_str_to_cstr(mrb, mrb_obj_as_string(mrb, mrb_ary_entry(backtrace, i)));
  }
}

mrb_value run_describe(mrb_state* mrb, void* userdata) {
  const auto* request = static_cast<const DescribeRequest*>(userdata);
  const mrb_value message = mrb_funcall(mrb, request->exception, "message", 0);
  const std::string said = mrb_str_to_cstr(mrb, mrb_obj_as_string(mrb, message));
  const std::string kind = mrb_obj_classname(mrb, request->exception);
  // "boom (RuntimeError)": what mruby's inspect of an exception said before 4.x wrapped it as
  // "#<RuntimeError: boom>", and what the tools read a message's place and hint from.
  *request->out = said.empty() || said == kind ? kind : said + " (" + kind + ")";
  append_backtrace(mrb, request->exception, *request->out);
  return mrb_nil_value();
}

constexpr const char* kTimeoutClass = "ScriptTimeout";  // what a call that ran past its budget ends with

// The error a call that runs too long ends with. Not a StandardError: a bare `rescue` does not
// take it for one of the script's own. (Rooted: a script removing the constant cannot free it.)
RClass* define_timeout_class(mrb_state* mrb) {
  RClass* timeout = mrb_define_class(mrb, kTimeoutClass, mrb->eException_class);
  mrb_gc_register(mrb, mrb_obj_value(timeout));
  return timeout;
}

}  // namespace

// (The interpreter's auxiliary data is how the code fetch hook and the bindings find their way
// back here: mruby 4.x took the allocator slot that used to carry the budget, and this is the
// slot it leaves free. It is the RubyVm, which holds both the budget and the host.)
RubyVm::RubyVm() : mrb_(mrb_open()), symbols_(mrb_) {
  if (mrb_ != nullptr) mrb_->ud = this;
  if (mrb_ == nullptr) throw std::runtime_error("cannot create the mruby interpreter");
  budget_.attach(mrb_, define_timeout_class(mrb_));
  reload_hooks_ = class_reload_hooks(mrb_, mrb_->class_class);
}

void RubyVm::set_budget(std::chrono::milliseconds budget) { budget_.set_limit(budget); }

void RubyVm::set_sampling(bool on) {
  sampler_.set_enabled(on);
  budget_.set_sampler(on ? &sampler_ : nullptr);
}

void RubyVm::hold_sampling(bool held) { budget_.set_sampler(held || !sampler_.enabled() ? nullptr : &sampler_); }

// What went wrong, as Ruby tells it: the exception inspected, then where it came from.
std::string RubyVm::describe_exception(mrb_value exception) {
  mrb_bool failed = false;
  std::string text;
  DescribeRequest request{exception, &text};
  // (Protected, and on a budget of its own: an exception's own inspect may raise, or never return.)
  const BudgetCall budgeted(budget_);
  mrb_protect_error(mrb_, run_describe, &request, &failed);
  const bool described = !failed && !text.empty();
  return described ? text : "unknown Ruby error";
}

// Runs `body` with a Ruby error coming back as a result, instead of leaving through C++.
RubyResult RubyVm::run_protected(mrb_protect_error_func* body, void* request) {
  mrb_bool failed = false;
  RubyResult result;
  {
    const BudgetCall budgeted(budget_);
    result.value = mrb_protect_error(mrb_, body, request, &failed);
  }
  if (failed) return failed_result(result.value, body == run_eval);
  return result;
}
RubyResult RubyVm::failed_result(mrb_value exception, bool evaluated_source) {
  // Quarantine failed declarations before even exception.inspect can run game callbacks.
  if (evaluated_source) finish_reload_failure();
  return {false, mrb_nil_value(), describe_exception(exception)};
}

RubyResult RubyVm::enable_reload_tracking() {
  reload_ownership_ = std::make_unique<ReloadOwnership>(mrb_);
  ObservationRequest request{reload_ownership_.get(), true};
  auto result = run_protected(run_observation, &request);
  if (!result.ok) reload_ownership_.reset();
  return result;
}
void RubyVm::finish_reload_failure() {
  if (!reload_ownership_) return;
  ObservationRequest request{reload_ownership_.get(), false};
  mrb_bool failed = false;
  const BudgetCall budgeted(budget_);
  mrb_protect_error(mrb_, run_observation, &request, &failed);
  if (failed) reload_ownership_->invalidate();
}

RubyVm::~RubyVm() {
  budget_.set_sampler(nullptr);
  budget_.set_limit(std::chrono::milliseconds(0));  // the watchdog lets go of the interpreter first
  reload_ownership_.reset();
  mrb_close(mrb_);
}

RubyResult RubyVm::check_syntax(const std::string& code, const std::string& file_name) {
  // The parse first, for where the error is: compiling what does not parse only prints the
  // compiler's own diagnostics and answers with an error that names no line.
  if (const std::optional<std::string> problem = syntax_error(mrb_, code)) return {false, mrb_nil_value(), *problem};
  EvalRequest request{&code, &file_name, true};
  const int arena = mrb_gc_arena_save(mrb_);
  RubyResult result = run_protected(run_eval, &request);
  result.value = mrb_nil_value();  // nothing ran: there is nothing to hand back
  mrb_gc_arena_restore(mrb_, arena);
  return result;
}

RubyResult RubyVm::eval(const std::string& code, const std::string& file_name) {
  EvalRequest request{&code, &file_name, false, reload_ownership_.get()};
  const int arena = mrb_gc_arena_save(mrb_);
  const RubyResult result = run_protected(run_eval, &request);
  mrb_gc_arena_restore(mrb_, arena);
  return result;
}

RubyResult RubyVm::call(mrb_value receiver, const char* method, std::initializer_list<mrb_value> args) {
  CallRequest request{receiver, method, args.begin(), static_cast<mrb_int>(args.size()), &symbols_};
  return run_protected(run_call, &request);
}

RubyResult RubyVm::call(mrb_value receiver, const char* method, const std::vector<mrb_value>& args) {
  CallRequest request{receiver, method, args.data(), static_cast<mrb_int>(args.size()), &symbols_};
  return run_protected(run_call, &request);
}

RubyResult RubyVm::call_with(mrb_value receiver, const char* method, const ArgumentsMaker& make) {
  MadeCallRequest request{receiver, method, &make, &symbols_};
  return run_protected(run_made_call, &request);
}

void budget_hook(mrb_state* mrb, const mrb_irep*, const mrb_code* pc, mrb_value*) {
  ScriptBudget& budget = static_cast<RubyVm*>(mrb->ud)->budget_keeper();
  if (ScriptSampler* sampler = budget.sampler()) sampler->on_instruction(mrb);
  if (budget.stop_requested()) budget.on_stop_request(mrb, pc);
}

}  // namespace redgem
