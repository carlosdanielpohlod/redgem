#include "editor/voice/text_insert.hpp"

#include <algorithm>
#include <cctype>

namespace redgem::voice {
namespace {

constexpr unsigned char kContinuationMask = 0xC0;  // the top two bits of a byte of UTF-8
constexpr unsigned char kContinuation = 0x80;      // ...say "inside a letter" when they are 10

bool inside_letter(const std::string& text, std::size_t at) {
  return at < text.size() && (static_cast<unsigned char>(text[at]) & kContinuationMask) == kContinuation;
}

// Where a letter starts, at `cursor` or before it.
std::size_t letter_start(const std::string& text, std::size_t cursor) {
  std::size_t at = std::min(cursor, text.size());
  while (at > 0 && inside_letter(text, at)) --at;
  return at;
}

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// The words would touch the text before them.
bool needs_space_before(const std::string& text, std::size_t at, const std::string& words) {
  return at > 0 && !is_space(text[at - 1]) && !is_space(words.front());
}

bool needs_space_after(const std::string& text, std::size_t at, const std::string& words) {
  return at < text.size() && !is_space(text[at]) && !is_space(words.back());
}

}  // namespace

Inserted insert_at(const std::string& text, std::size_t cursor, const std::string& words) {
  const std::size_t at = letter_start(text, cursor);
  if (words.empty()) return {text, at};
  std::string middle = words;
  if (needs_space_before(text, at, words)) middle.insert(middle.begin(), ' ');
  if (needs_space_after(text, at, words)) middle += ' ';
  return {text.substr(0, at) + middle + text.substr(at), at + middle.size()};
}

}  // namespace redgem::voice
