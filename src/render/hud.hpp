#pragma once

// What is drawn flat over the game, in pixels from the top-left corner: plain descriptions, made
// by whoever has something to show (scripts, the touch controls) and drawn by the renderer.

#include <string>

#include "scene/scene_desc.hpp"

namespace redgem {

// A part of a picture, in its own pixels; one with no width is the whole picture.
struct PicturePart {
  float x = 0.0f;
  float y = 0.0f;
  float width = 0.0f;
  float height = 0.0f;
};

// One thing a script draws over the game this frame (UI.text, UI.rect, UI.gradient, UI.image), or
// where what follows is drawn (UI.clip): only inside a box (Clip, x/y/width/height), or anywhere
// again (Unclip).
struct HudItem {
  // Hold keeps what the frame's picture shows so far (the world, under the UI) for the frames
  // after; Held draws what was kept, over its rectangle, tinted (a dissolve or a wipe:
  // Camera.cut_to).
  enum class Kind { Text, Rect, Gradient, Image, Clip, Unclip, Hold, Held };
  Kind kind = Kind::Text;
  std::string text;  // the text, or the image's name (a file in the game's images/ folder)
  std::string font;  // UI text face in fonts/, or a chain of them (font_chain.hpp); empty: the built-in face
  int x = 0;
  int y = 0;
  int width = 0;  // rectangles, images and clips
  int height = 0;
  int size = 0;         // text height
  float radius = 0.0f;  // rounded corners of a rectangle, in pixels
  // Pixels an image drawn at its own size (width and height 0) takes for each of its own: the
  // interface's scale (UI.scale).
  float scale = 1.0f;
  PicturePart part;  // the part of an image drawn (the whole of it unless a script says)
  Color color;       // a gradient's top; what an image is tinted with
  Color bottom;      // a gradient's bottom
  // Hold: the frame whose picture it keeps; Held: the frame whose kept picture it draws (nothing
  // when the renderer keeps another, say a hold that was never painted).
  long long kept_frame = 0;
  // Held: how much of the kept picture's width is gone from the left, 0 to 1 (a wipe's edge has
  // crossed that much of it; none of it for a dissolve, which fades the whole picture).
  float wiped = 0.0f;
};

// One of the controls a touch screen shows, as a see-through circle.
struct ControlCircle {
  // How much it stands out: the ring a stick moves in is always faint; a button is faint until a
  // finger is on it.
  enum class Look { Base, Resting, Pressed };
  float x = 0.0f;
  float y = 0.0f;
  float radius = 0.0f;
  Look look = Look::Resting;
};

}  // namespace redgem
