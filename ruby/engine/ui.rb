# Drawing over the game: HUDs and menus. Everything here is "immediate": call it every frame from
# a behaviour's update, and it is drawn that frame. Positions are from the top-left corner; UI.width
# and UI.height are the size of what the game is drawn in. With an anchor (see ui_layout.rb), x and
# y are offsets from a corner, an edge's middle or the middle of the screen.
#
# Every position and size (of a box, a text, a margin, an anchor's offset) is in units of the
# screen the game lays its interface out for: game.json's "ui": {"reference": [1920, 1080],
# "match": "height"} (its own window, its height matched, unless it says). On another screen a
# unit is UI.scale pixels: the screen's height over the reference's ("width": its width over the
# reference's; "fit": the smaller of the two), times the player's Settings.ui_scale. So a HUD
# takes the same share of the screen at 720p and at 4K, and its texts are drawn, sharp, at the
# pixels they take. UI.width and UI.height are the screen in units (with a height matched,
# UI.height is the reference's); UI.pixel_width and UI.pixel_height are its pixels. UI.mouse_x
# and UI.mouse_y are where the pointer is, in units, which is where clicks and taps land.
#
#   UI.text("Score: #{@score}", x: 20, y: 20, size: 28, color: :gold)
#   UI.text("Lives: #{@lives}", anchor: :top_right, x: -20, y: 20)
#   Game.quit if UI.button("Quit", x: 40, y: 200, width: 220, height: 56)
#
# How the widgets look (their colors, the font, the buttons' shape) is the theme's (UI.theme, see
# UI::Theme): what a call does not say, the theme does.
module UI
  DEFAULT_SIZE = 24
  OPAQUE = 255

  COLORS = {
    white: [255, 255, 255],
    black: [0, 0, 0],
    red: [230, 41, 55],
    green: [0, 228, 48],
    blue: [0, 121, 241],
    yellow: [253, 249, 0],
    gold: [255, 203, 0],
    orange: [255, 161, 0],
    gray: [130, 130, 130],
    dark: [24, 20, 24],
    ruby: [225, 29, 72]
  }.freeze

  FIELD_MAX_LENGTH = 64
  FIELD_CARET = "_".freeze
  COMPOSITION_UNDERLINE = 2  # how thick the line under what an input method is composing is
  SECRET_LETTER = "*".freeze  # what a secret text field shows for each letter
  CONTINUATION_MASK = 0xC0
  CONTINUATION_BITS = 0x80
  WHOLE_PICTURE = [0, 0, 0, 0].freeze   # an image's part that is all of it
  UNTINTED = :white

  # Where the pointer (the mouse, a finger) is, in units of the interface (and of what UI.shifted
  # moved: it is over what is drawn where it shows).
  def self.mouse_x = Input.mouse_x / scale - shift[0]
  def self.mouse_y = Input.mouse_y / scale - shift[1]

  # A color [r, g, b] darkened to a share of its brightness.
  def self.shade(color, share) = rgb(color).map { |channel| (channel * share).to_i }

  # How tall the text of a button or a text field of that height is.
  def self.label_size(height) = (height * theme[:sizes, :label_share]).to_i

  # Units between a button's, a row's or a text field's edge and its text.
  def self.padding = theme[:button, :padding]

  # Where something `size` tall starts to sit in the middle of a span from `start`, `length` long.
  def self.centered(start, length, size) = start + (length - size) / 2

  def self.rgb(color)
    color.is_a?(Array) ? color : COLORS.fetch(color) { raise ArgumentError, "unknown color #{color.inspect}" }
  end

  # align: :left (x is the left edge), :center (x is the middle) or :right (x is the right edge).
  # width: the text wraps at word boundaries to lines no wider (UI.wrap); each line, and each of
  # the text's own line breaks, starts LINE_SPACING times the size below the last. With an anchor,
  # the text's box (as wide as width:, or its widest line) sits at it by its matching corner, and
  # align lays the lines out inside that box.
  # color: the theme's text color unless given.
  def self.text(text, x:, y:, size: DEFAULT_SIZE, color: nil, alpha: OPAQUE, align: :left, width: nil,
                anchor: nil)
    lines = text_lines(text, width, size)
    box = { width: text_box_width(lines, size, width, anchor, align), height: lines_height(lines.size, size) }
    left, top = text_corner(box, x, y, anchor, align)
    block = TextBlock.new(left, top, box[:width], size, align)
    look = [size.to_i, *rgb(color || theme[:colors, :text]), faded(alpha)]
    lines.each_with_index { |line, row| __text(line, *shifted_point(*block.line_at(line, row)), *look) }
  end

  def self.text_width(text, size: DEFAULT_SIZE) = __text_width(text.to_s, size.to_i)

  # A filled rectangle; radius rounds its corners (units).
  def self.rect(x:, y:, width:, height:, color: :black, alpha: OPAQUE, radius: 0, anchor: nil)
    box = placed(anchor, x, y, width, height)
    __rect(*shifted_box(box), *rgb(color), faded(alpha), radius.to_f)
  end

  # A filled rectangle that goes from the `top` color at its top to the `bottom` one at its bottom.
  def self.gradient(x:, y:, width:, height:, top:, bottom:, alpha: OPAQUE, anchor: nil)
    box = placed(anchor, x, y, width, height)
    __gradient(*shifted_box(box), *rgb(top), faded(alpha), *rgb(bottom), faded(alpha))
  end

  # A picture from the game's images/ folder (UI.image(:logo) draws images/logo.png). Without a
  # width and height it is drawn at its own size; with only one, the other follows its shape. An
  # anchor places it by the width and height given (0 for one not given). part: [x, y, width,
  # height] of the picture, in its own pixels, draws only that part of it; tint: a color it is
  # multiplied by (white leaves it as it is).
  def self.image(name, x:, y:, width: 0, height: 0, alpha: OPAQUE, anchor: nil, part: WHOLE_PICTURE, tint: UNTINTED)
    box = placed(anchor, x, y, width, height)
    __image(name.to_s, *shifted_box(box), *rgb(tint), faded(alpha), *part.map(&:to_f))
  end

  # [width, height] of a picture of images/, in its own pixels (read from its file once); nil when
  # the game has none of that name.
  def self.image_size(name)
    sizes = @image_sizes ||= {}
    sizes.key?(name.to_s) ? sizes[name.to_s] : sizes[name.to_s] = __image_size(name.to_s)
  end

  # A box to type in. Returns the text after this frame's typing: keep it and pass it back. A
  # secret one (a password) shows a star for each letter. What an input method is composing
  # (Input.composition) shows after the text, underlined, until it is committed and joins it. On
  # a phone, the system's keyboard is up while a text field is drawn (see UI.keyboard_visible?).
  #   @name = UI.text_field(@name, x: 40, y: 200, width: 320, height: 48)
  def self.text_field(value, x:, y:, width:, height:, max_length: FIELD_MAX_LENGTH, color: nil,
                      text_color: nil, secret: false, anchor: nil)
    box = placed(anchor, x, y, width, height)
    value = typed_into(value, max_length)
    shown = secret ? SECRET_LETTER * letters(value) : value
    __text_field_drawn(clicked?(mouse_over?(**box)), *caret_pixels(box, shown + Input.composition))
    draw_field(shown, box, color, text_color)
    value
  end

  # Where a field's caret is, in the window's pixels: an input method's candidate window sits
  # there, under what is being composed.
  def self.caret_pixels(box, shown)
    size = label_size(box[:height])
    x = box[:x] + padding + text_width(shown, size: size)
    shifted_point(x, box[:y] + box[:height]).map { |at| (at * scale).to_i }
  end

  # A text field's text after this frame's typing: what was typed added, a letter taken off by
  # Backspace, and cut to max_length letters.
  def self.typed_into(value, max_length)
    value = value.to_s + Input.text
    value = chop(value) if Input.pressed?(:backspace)
    value = chop(value) while letters(value) > max_length
    value
  end

  # A text field's box and what it shows, what is being composed underlined, the caret after it.
  def self.draw_field(shown, box, color, text_color)
    color ? face(box, rgb(color)) : plain_face(box)   # (a color of its own: not the theme's skin)
    size = label_size(box[:height])
    text(shown + Input.composition + FIELD_CARET, x: box[:x] + padding,
                                                  y: centered(box[:y], box[:height], size), size: size,
                                                  color: text_color || theme[:colors, :text])
    underline_composition(shown, box, size, text_color)
  end

  def self.underline_composition(shown, box, size, text_color)
    return if Input.composition.empty?

    x = box[:x] + padding + text_width(shown, size: size)
    y = centered(box[:y], box[:height], size) + size
    rect(x: x, y: y, width: text_width(Input.composition, size: size), height: COMPOSITION_UNDERLINE,
         color: text_color || theme[:colors, :text])
  end

  # A text without its last letter: all of that letter's bytes (accented letters take several).
  def self.chop(text)
    size = text.bytesize - 1
    size -= 1 while inside_letter?(text, size)
    size.positive? ? text.byteslice(0, size) : ""
  end

  # Whether the byte at `index` is one of a letter's later bytes: the letter starts before it.
  def self.inside_letter?(text, index) = index.positive? && continuation?(text.getbyte(index))

  # How many letters a text has, however many bytes each takes.
  def self.letters(text) = text.bytes.count { |byte| !continuation?(byte) }

  # In UTF-8, the bytes of a letter after its first all look like 10xxxxxx.
  def self.continuation?(byte) = (byte & CONTINUATION_MASK) == CONTINUATION_BITS

  # Whether the pointer is over a box, and inside what UI.clip draws in (if it draws in one).
  def self.mouse_over?(x:, y:, width:, height:)
    pointer_in?({ x: x, y: y, width: width, height: height }) && pointer_in_clip?
  end

  # Draws a button and returns true on the frame it is clicked (the left button is released over
  # it). A focused one (see UI::Focus) is ringed, and the confirm key or a gamepad's A clicks it
  # (`confirm: UI::GAMEPAD_CONFIRM` leaves Enter to a text field). A disabled one is grayed and
  # does nothing. Its colors and shape are the theme's unless given; icon: a picture of images/
  # drawn before its label. (UI.draw_button draws one without hearing the mouse or the keys.)
  def self.button(label, x:, y:, width:, height:, color: nil, hover_color: nil, text_color: nil, size: nil,
                  focused: false, confirm: CONFIRM, anchor: nil, disabled: false, icon: nil)
    box = placed(anchor, x, y, width, height)
    state = button_state(box, focused, disabled: disabled)
    draw_button(label, box, state, color: color, hover_color: hover_color, text_color: text_color, size: size,
                                   icon: icon)
    !disabled && worked?(box, focused, confirm)
  end

  # What a button in a box is this frame (UI::ButtonState): focused, under the pointer, held down.
  def self.button_state(box, focused, disabled: false, id: nil)
    over = mouse_over?(**box)
    ButtonState.new(focused: focused, hover: over, pressed: held?(over), disabled: disabled, id: id)
  end

  # What the left button of the mouse does to a button the pointer may be `over`.
  def self.held?(over) = over && Input.mouse_down?(:left)
  def self.clicked?(over) = over && Input.mouse_released?(:left)
end
