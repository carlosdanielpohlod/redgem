# The menus' loading screen (see game_menu_loading.rb): which theme it is drawn with, what its
# theme's loading section takes, where its bar goes and what a scene is called on it. (That it is
# drawn while a scene loads, with the load's progress: tests/integration/load_progress_test.cpp.)
class GameMenuLoadingTest < RedGemTest::Case
  def setup
    UI.theme = nil
    GameMenu.theme = nil
    GameMenu::LoadingScreen.theme = nil
  end

  def screen = GameMenu::LoadingScreen

  def test_with_no_theme_it_has_the_engines_look
    assert_equal UI::Theme.default.to_h, screen.theme.to_h
    assert_equal UI::Theme::DEFAULTS[:loading], screen.theme[:loading]
  end

  def test_it_takes_the_menus_theme_and_its_own_over_it
    GameMenu.theme = { colors: { accent: :gold, track: :blue } }
    screen.theme = { colors: { track: :green }, loading: { bar_width: 600 } }
    assert_equal %i[gold green], screen.theme[:colors].values_at(:accent, :track)
    assert_equal 600, screen.theme[:loading, :bar_width]
    assert_equal UI::Theme::DEFAULTS[:loading][:bar_height], screen.theme[:loading, :bar_height]
  end

  def test_a_wrong_loading_setting_is_refused_with_what_is_wrong
    error = assert_raises(ArgumentError) { screen.theme = { loading: { bar_width: -3 } } }
    assert error.message.include?("theme.loading.bar_width must be a number above 0"), error.message
    error = assert_raises(ArgumentError) { screen.theme = { loading: { bar: 3 } } }
    assert error.message.include?("theme.loading.bar is not a theme setting"), error.message
  end

  def test_its_spinner_can_be_taken_away
    screen.theme = { loading: { spinner: nil } }
    assert_nil screen.theme[:loading, :spinner]
    screen.theme = nil
  end

  def test_game_json_can_style_it_as_a_screen_of_the_menu
    menu, problems = UI::Theme.read_menu({ "screens" => { "loading" => { "loading" => { "top" => 0.7 } } } })
    assert_equal [], problems
    assert_equal({ loading: { top: 0.7 } }, menu[:screens]["loading"])
  end

  def test_its_bar_is_in_the_middle_as_wide_as_the_theme_says
    screen.theme = { loading: { bar_width: 300, bar_height: 12 } }
    drawn = screen.instance
    width = drawn.scaled(300)
    assert_equal [(UI.width - width) / 2, width, drawn.scaled(12)], drawn.bar_box.values_at(:x, :width, :height)
  end

  def test_a_scene_is_called_by_its_text_or_else_by_its_name
    assert_equal "level2", screen.shown_name("level2")
  end
end
