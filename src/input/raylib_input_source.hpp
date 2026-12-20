#pragma once

#include "input/input.hpp"

namespace redgem {

// Reads the real keyboard, mouse and gamepad through raylib. Requires an open window. (A touch
// screen's fingers are read by TouchInputSource, which a program for a touch screen puts in front
// of this one.) While a text field is drawn, an input method's composition is read from the
// window itself where the system offers it (Windows), since raylib and the GLFW inside it expose
// no pre-edit text; elsewhere its committed text still arrives as typed letters.
class RaylibInputSource final : public InputSource {
 public:
  bool is_key_down(Key key) const override;
  MouseSample mouse() const override;
  GamepadSample gamepad(std::size_t pad) const override;
  std::string typed_text() const override;
  TextComposition composition() const override;
  void request_text_input(const TextInputRequest& request) override;
};

}  // namespace redgem
