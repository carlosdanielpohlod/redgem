#pragma once

// Dictated words going into the message box where its cursor is.

#include <cstddef>
#include <string>

namespace redgem::voice {

// The box's text with the words in, and where its cursor goes (just after them).
struct Inserted {
  std::string text;
  std::size_t cursor = 0;
};

// Puts `words` into `text` at `cursor` (a byte offset: one past the end, or inside a letter of
// several bytes, is taken back to where a letter starts), with a space before them when they would
// touch the word before, and one after them when they would touch the word after.
Inserted insert_at(const std::string& text, std::size_t cursor, const std::string& words);

}  // namespace redgem::voice
