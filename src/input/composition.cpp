#include "input/composition.hpp"

#include <algorithm>
#include <utility>

namespace redgem {
namespace {

constexpr unsigned char kContinuationMask = 0xc0;  // a UTF-8 letter's later bytes are 10xxxxxx
constexpr unsigned char kContinuationBits = 0x80;

bool inside_letter(const std::string& text, std::size_t at) {
  return at < text.size() && (static_cast<unsigned char>(text[at]) & kContinuationMask) == kContinuationBits;
}
// A cursor inside a letter's bytes moves to the letter's start.
std::size_t letter_start(const std::string& text, std::size_t cursor) {
  cursor = std::min(cursor, text.size());
  while (cursor > 0 && inside_letter(text, cursor)) --cursor;
  return cursor;
}

}  // namespace

void CompositionTracker::update(std::string preedit, std::size_t cursor) {
  current_.cursor = letter_start(preedit, cursor);
  current_.preedit = std::move(preedit);
}

void CompositionTracker::commit(const std::string& text) {
  committed_ += text;
  end();
}

void CompositionTracker::end() { current_ = TextComposition{}; }

std::string CompositionTracker::take_committed() {
  std::string taken = std::move(committed_);
  committed_.clear();
  return taken;
}

}  // namespace redgem
