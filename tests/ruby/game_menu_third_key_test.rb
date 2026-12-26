# A third key for one action, on the menu's controls page: it shows in a cell of its own (a fourth
# shares that cell), a key caught for the third cell is added beside the first two or takes the
# third's place alone, clearing it, a conflict marked on it alone, and reaching it with right.
# (The first two cells: game_menu_second_bindings_test.rb.)
class << UI
  # What the test presses this frame: [keys, gamepad buttons] pairs, as UI's constants name them.
  attr_accessor :pressed_now

  def pressed_any?(controls, pad: Input::FIRST_PAD)
    (pressed_now || []).include?(controls) && pad == Input::FIRST_PAD
  end

  def mouse_over?(**_box) = false
end

class GameMenuThirdKeyTest < RedGemTest::Case
  KEYS = GameMenu::ControlsPage::KEYS
  BUTTONS = GameMenu::ControlsPage::BUTTONS
  FIRST = 0
  SECOND = 1
  THIRD = 2
  Row = GameMenu::ControlsPage::Row
  JUMP = Row.new(:jump, nil)
  RUN = Row.new(:run, nil)
  UP = Row.new(:vertical, :positive)

  def setup
    Input.cancel_capture
    Input.reset_bindings
    UI.pressed_now = []
  end

  def page = GameMenu::ControlsPage.new
  def key_texts(shown, row) = [FIRST, SECOND, THIRD].map { |slot| shown.text(row, KEYS, slot) }

  # A menu showing the controls page, and the page.
  def opened_page
    menu = GameMenu.new
    menu.__configure({ title: "Coin Rush", start_open: false, journal: false })
    menu.start
    menu.show(:controls)
    [menu, menu.screens[:controls]]
  end

  def test_a_key_caught_for_the_third_cell_is_added_and_the_first_two_stay
    Input.bind(:jump, key: :k)
    rebinding = page
    rebinding.capture(JUMP, KEYS, THIRD)
    assert_equal [JUMP, KEYS, THIRD], rebinding.waiting
    Input.__captured("key:j", nil)
    assert_equal ["key:space", "key:k", "key:j", "pad:a"], Input.bindings(:jump)
    assert_equal %w[Space K J], key_texts(rebinding, JUMP)
  end

  def test_a_key_caught_for_the_third_cell_replaces_only_the_third
    Input.bind(:vertical, key: :i, side: :positive)
    page.capture(UP, KEYS, THIRD)
    Input.__captured("key:k", nil)
    assert_equal ["key:w", "key:up", "key:k"], Input.bindings(:vertical)[:positive]
    page.capture(UP, KEYS, FIRST)
    Input.__captured("key:j", nil)
    assert_equal ["key:j", "key:up", "key:k"], Input.bindings(:vertical)[:positive],
                 "the second and third keep their places"
  end

  def test_rebinding_the_third_cell_takes_a_fourth_key_with_it
    Input.bind(:vertical, key: :i, side: :positive)
    Input.bind(:vertical, key: :k, side: :positive)
    page.capture(UP, KEYS, THIRD)
    Input.__captured("key:j", nil)
    assert_equal ["key:w", "key:up", "key:j"], Input.bindings(:vertical)[:positive]
  end

  def test_clearing_the_third_cell_leaves_the_first_two
    Input.bind(:vertical, key: :i, side: :positive)
    page.clear(UP, KEYS, THIRD)
    assert_equal ["key:w", "key:up"], Input.bindings(:vertical)[:positive]
  end

  def test_a_third_key_on_another_row_marks_that_cell_alone
    marked = page
    Input.bind(:run, key: :k)
    Input.bind(:run, key: :space)
    assert marked.conflict?(RUN, KEYS, THIRD)
    refute marked.conflict?(RUN, KEYS, SECOND)
  end

  def test_right_reaches_the_third_keys_cell_before_the_buttons
    menu, controls = opened_page
    pressing(UI::DOWN) { menu.update(0) }
    2.times { pressing(UI::RIGHT) { menu.update(0) } }
    assert_equal [KEYS, THIRD], [controls.column, controls.slot]
    pressing(UI::RIGHT) { menu.update(0) }
    assert_equal [BUTTONS, FIRST], [controls.column, controls.slot]
  end

  def pressing(*controls)
    UI.pressed_now = controls
    yield
  ensure
    UI.pressed_now = []
  end
end
