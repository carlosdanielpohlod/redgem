#pragma once

#include <string>

#include "input/composition.hpp"

namespace redgem::windows_ime {

// An input method's composition on Windows, read from the game's window through IMM32 while a
// text field is drawn: raylib and the GLFW inside it expose no pre-edit text, and the system's
// own composition window would draw it away from the field. Elsewhere these do nothing (an input
// method's committed text still arrives as typed letters there).

// A text field is drawn (or no longer is), with its caret in the window's pixels when it has
// one: the composition is read from `window` (the window handle raylib gives) while it is, and
// the candidate window is put by the caret.
void field_shown(bool shown, bool has_caret, int caret_x, int caret_y, void* window);
// What is being composed now.
TextComposition composition();
// What the composition committed since this was last asked, as text typed.
std::string take_committed();

}  // namespace redgem::windows_ime
