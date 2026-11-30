#include "editor/preview_calls.hpp"

#include <mruby.h>
#include <mruby/string.h>

#include "script/ruby_vm.hpp"

namespace redgem {
namespace {

constexpr const char* kPreviewModule = "EditorPreview";
constexpr const char* kWhere = "editor_preview.rb";

// A method of EditorPreview called with these texts (the module's own error when it is not there).
RubyResult called(RubyVm& vm, const std::string& method, const std::vector<std::string>& args) {
  RubyResult module = vm.eval(kPreviewModule, kWhere);
  if (!module.ok) return module;
  return vm.call_with(module.value, method.c_str(), [&args](mrb_state* mrb) {
    std::vector<mrb_value> values;
    values.reserve(args.size());
    for (const std::string& arg : args) values.push_back(mrb_str_new(mrb, arg.data(), arg.size()));
    return values;
  });
}

}  // namespace

std::optional<std::string> preview_answer(RubyVm& vm, const std::string& method, const std::vector<std::string>& args,
                                          std::string& error) {
  const int arena = mrb_gc_arena_save(vm.state());
  const RubyResult answer = called(vm, method, args);
  const bool told = answer.ok && mrb_string_p(answer.value);
  std::optional<std::string> text;
  if (told) text = std::string(RSTRING_PTR(answer.value), static_cast<std::size_t>(RSTRING_LEN(answer.value)));
  mrb_gc_arena_restore(vm.state(), arena);
  error = answer.ok ? std::string() : answer.error;
  return text;
}

}  // namespace redgem
