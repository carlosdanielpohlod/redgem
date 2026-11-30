# What the editor's Menu panel asks of the engine (editor_preview_menu.rb): the theme's keys and
# defaults, what is wrong with a "menu" section, and a menu drawn with the section as it is edited.
class EditorPreviewMenuTest < RedGemTest::Case
  def setup
    GameMenu.theme = nil
    GameMenu.open_menus.clear
  end

  def teardown = GameMenu.__use_settings(nil)

  # A screen that counts how often it was opened.
  class CountedScreen < GameMenu::Screen
    attr_reader :times_opened

    def opened
      @times_opened = (@times_opened || 0) + 1
      super
    end
  end

  def schema = HTTP.__parse_json(EditorPreview.__menu_schema)

  def key_named(keys, name) = keys.find { |key| key["name"] == name }

  def test_the_schema_lists_every_key_in_order_with_its_kind
    keys = schema["keys"]
    assert_equal(UI::Theme::SCHEMA.keys.map(&:to_s), keys.map { |key| key["name"] })
    colors = key_named(keys, "colors")["keys"]
    assert_equal({ "name" => "shade", "kind" => "color", "optional" => true }, key_named(colors, "shade"))
    align = key_named(key_named(keys, "layout")["keys"], "align")
    assert_equal ["enum", %w[left center right]], [align["kind"], align["names"]]
  end

  def test_the_schema_has_the_defaults_the_colors_the_option_ids_and_the_screens
    told = schema
    assert_equal "dark", told["defaults"]["colors"]["button"]
    assert_equal [255, 203, 0], told["colors"]["gold"]
    assert told["option_ids"].include?("play_again")
    assert_equal GameMenu::SCREENS.map(&:to_s), told["screens"]
  end

  def test_a_section_is_checked_as_game_json_would_be
    assert_equal [], HTTP.__parse_json(EditorPreview.__menu_problems('{"theme": {"colors": {"button": "#203040"}}}'))
    problems = HTTP.__parse_json(EditorPreview.__menu_problems('{"theme": {"layout": {"align": "up"}}}'))
    assert problems.first.include?("theme.layout.align must be one of left, center, right")
  end

  def test_a_menu_takes_a_section_given_in_place_of_game_json
    menu = GameMenu.new
    menu.__configure({ start_open: false, journal: false })
    problems = GameMenu.__use_settings({ "theme" => { "colors" => { "button" => "red" } },
                                         "screens" => { "pause" => { "colors" => { "hover" => "gold" } } } })
    assert_equal [], problems
    assert_equal :red, menu.theme_of(:pause)[:colors, :button]
    assert_equal :gold, menu.theme_of(:pause)[:colors, :hover]
  end

  def test_a_preview_of_the_open_screen_does_not_open_it_again
    menu = GameMenu.new
    menu.__configure({ start_open: false, journal: false })
    counted = CountedScreen.new(heading: "Paused")
    menu.screens[:pause] = counted
    menu.__preview(:pause)
    menu.__preview(:pause)
    assert_equal [:pause, 1], [menu.screen, counted.times_opened]
  end

  def test_every_menu_has_the_screens_and_option_ids_the_panel_offers
    menu = GameMenu.new
    assert_equal GameMenu::SCREENS, menu.screens.keys
    ids = menu.screens.values.flat_map { |screen| screen.option_extras.map { |extra| extra[:id] } }.compact
    assert_equal [], ids.uniq - GameMenu::OPTION_IDS
  end
end
