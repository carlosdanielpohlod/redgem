#pragma once

#include <cstddef>
#include <string>

namespace redgem {

// What an input method is composing (its pre-edit text): the letters not yet committed, as a
// Japanese or Chinese keyboard builds a word from its sounds, shown in the field while the player
// picks. The cursor is a byte offset in the pre-edit text. Empty when nothing is being composed.
struct TextComposition {
  std::string preedit;
  std::size_t cursor = 0;
  bool active() const { return !preedit.empty(); }
};

// An input method's composition as its events arrive: the pre-edit text changes as the player
// types, a commit hands over finished text (which then reads as typed) and may leave a new
// pre-edit behind, and the composition ends when it is committed whole or called off.
class CompositionTracker {
 public:
  // The pre-edit text now, with its cursor at a byte offset in it.
  void update(std::string preedit, std::size_t cursor);
  // Finished text from the composition: it joins what was typed, and the pre-edit is gone
  // until the next update says what is being composed now.
  void commit(const std::string& text);
  // The composition is over, committed or called off: no pre-edit text.
  void end();
  const TextComposition& current() const { return current_; }
  // What was committed since this was last asked, as text typed.
  std::string take_committed();

 private:
  TextComposition current_;
  std::string committed_;
};

}  // namespace redgem
