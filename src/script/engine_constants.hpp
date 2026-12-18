#pragma once

#include <mruby.h>

#include <cstddef>
#include <string>
#include <vector>

namespace redgem {

// The constants of a game's Ruby when its scripts start: the engine's classes and modules
// (Vector3, Scene, Input...), the constants inside them (Input::PLAYERS...), its prelude's, and
// Ruby's own. A script that sets one of them to something else (`Vector3 = 5`,
// `Input.const_set(:PLAYERS, 5)`) or removes it would break every engine call that uses it;
// instead the host puts it back and reports the script's mistake (see ScriptHost). mruby sets a
// constant without asking anyone, so this is a check after the fact, not a lock.
class EngineConstants {
 public:
  // Remembers every constant defined now, at the top level and inside the classes and modules
  // among them, and keeps their owners and values alive.
  void remember(mrb_state* mrb);
  // Puts back each remembered constant a script set to something else or removed; the names put
  // back, as a script writes them (`Vector3`, `Input::PLAYERS`). One Ruby refuses to put back (a
  // script froze its owner) is named once, said to be stuck.
  std::vector<std::string> restore(mrb_state* mrb);
  std::size_t size() const { return watched_.size(); }

 private:
  struct Watched {
    mrb_sym name;
    std::string shown;   // as a script writes it: `Vector3`, `Input::PLAYERS`
    bool stuck = false;  // could not be put back, and already said so
  };
  std::vector<Watched> watched_;
  // The remembered owners and values, two per watched constant, in its order: a root of the
  // collector, which ObjectSpace does not list (so a script can neither empty it nor let a
  // replaced class be freed).
  mrb_value kept_ = mrb_nil_value();
};

// What a script is told when it set the engine's constants `names` to something else.
std::string reassigned_constants_error(const std::vector<std::string>& names);

}  // namespace redgem
