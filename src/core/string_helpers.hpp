#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace redgem {

// The text in small letters (ASCII ones; anything else is left as it is).
inline std::string lowered(std::string text) {
  for (char& letter : text) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  return text;
}

// Whether `text` starts with `prefix` (an empty prefix: always).
inline bool starts_with(std::string_view text, std::string_view prefix) {
  return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

// Whether `text` ends with `suffix` (an empty suffix: always).
inline bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace redgem
