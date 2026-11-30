#pragma once

// Calls to ruby/engine/editor_preview*.rb: the module EditorPreview, which answers the editor's
// panels (the Story panel, the Menu panel) with JSON text.

#include <optional>
#include <string>
#include <vector>

namespace redgem {

class RubyVm;

// What a method of EditorPreview answers when given these texts. Nothing when it raised (`error`
// says why) or answered no text (`error` stays empty).
std::optional<std::string> preview_answer(RubyVm& vm, const std::string& method, const std::vector<std::string>& args,
                                          std::string& error);

}  // namespace redgem
