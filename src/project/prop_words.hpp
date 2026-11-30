#pragma once

// The properties of an object the engine reads (scene/props.hpp), as the tools set them
// (`prop.body=dynamic`): each with the values it takes, checked before it is set, so that a typo
// in a value is said at once rather than read as a default when the game plays (docs: levels.md,
// Custom properties; mcp.md, Property words). A property of no word here is the game's own, and
// takes anything.

#include <string>
#include <vector>

#include "scene/property.hpp"

namespace redgem::tools {

// What is wrong with `value` for the property `key` of an object; empty when it takes it, or
// when the engine reads no property of that name. An environment object (environment = true) is
// held to its settings too (render/environment_settings.hpp).
std::string prop_value_problem(const std::string& key, const PropertyValue& value, bool environment_object);

// The words, as the docs list them.
std::vector<std::string> prop_word_keys();

}  // namespace redgem::tools
