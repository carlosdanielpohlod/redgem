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

// `text` without the `blanks` at its ends: each place that trims says which blanks are its own
// (spaces and tabs for a header's value, spaces and dots for a folder's name). An empty set of
// blanks trims nothing off that end.
inline std::string_view trimmed(std::string_view text, std::string_view leading_blanks,
                                std::string_view trailing_blanks) {
  const std::size_t first = text.find_first_not_of(leading_blanks);
  if (first == std::string_view::npos) return {};
  const std::size_t last = text.find_last_not_of(trailing_blanks);
  if (last == std::string_view::npos || last < first) return {};
  return text.substr(first, last - first + 1);
}

// The same, with one set of blanks for both ends.
inline std::string_view trimmed(std::string_view text, std::string_view blanks) {
  return trimmed(text, blanks, blanks);
}

// Whether `text` ends with `suffix` (an empty suffix: always).
inline bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace redgem
