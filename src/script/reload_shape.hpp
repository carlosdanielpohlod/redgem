#pragma once
#include <mruby.h>
#include <mutex>
#include <optional>
#include <string>

namespace redgem {
// Only class declarations whose evaluation defines methods and literal constants are reloadable.
// Arbitrary executable class/file setup needs a fresh Play session.
void require_reload_shape(mrb_state* mrb, const std::string& code, const std::string& class_name,
                          const std::string& superclass);
// The first syntax error in the code, as "line N: message", or nothing when it parses. (The
// interpreter's own SyntaxError no longer says where, since the Prism compiler.)
std::optional<std::string> syntax_error(mrb_state* mrb, const std::string& code);
// The one lock every script compile takes: the Prism compiler keeps process-wide state even
// built thread-local (a room compiling beside another still segfaulted in codegen), so parses
// and code generation go one at a time, while running what was compiled does not wait.
std::recursive_mutex& script_compile_mutex();
}  // namespace redgem
