# The editor's Menu panel (src/editor/menu_preview.hpp): what a menu theme has, what is wrong with
# game.json's "menu" section as it is edited, and a game played from the editor showing a screen of
# its menu with that section. Each call answers JSON text. The editor asks; a game has no use for it.
module EditorPreview
  class << self
    # What the panel draws its fields from: every key of a theme in the schema's order, with its
    # kind (or its keys, for a section), the engine's defaults, the named colors, the options' ids
    # and the screens every menu has.
    def __menu_schema
      HTTP.__json({ keys: schema_keys(UI::Theme::SCHEMA), defaults: UI::Theme::DEFAULTS, colors: UI::COLORS,
                    option_ids: GameMenu::OPTION_IDS, screens: GameMenu::SCREENS })
    end

    # What cannot be used of a "menu" section (JSON text), a line each.
    def __menu_problems(text) = HTTP.__json(UI::Theme.read_menu(menu_settings(text)).last)

    # In a game played from the editor: its menu shows `screen`, drawn with `text` as game.json's
    # "menu" section. A game without a menu gets one, on its camera. Answers what cannot be used of
    # the section.
    def __show_menu(text, screen)
      problems = GameMenu.__use_settings(menu_settings(text))
      preview_menu.__preview(screen.to_sym)
      HTTP.__json(problems)
    end

    private

    # The section as the menu takes game.json's: its keys as texts (see UI.__menu_settings).
    def menu_settings(text) = keys_as_texts(HTTP.__parse_json(text))

    def keys_as_texts(value)
      return value.map { |item| keys_as_texts(item) } if value.is_a?(Array)
      return value unless value.is_a?(Hash)

      value.each_with_object({}) { |(key, item), texts| texts[key.to_s] = keys_as_texts(item) }
    end

    def schema_keys(schema) = schema.map { |key, kind| schema_key(key, kind) }

    # {name:, keys:} for a section, {name:, kind: "enum", names:} for a choice of names, else
    # {name:, kind:, optional:}.
    def schema_key(key, kind)
      return { name: key, keys: schema_keys(kind) } if kind.is_a?(Hash)
      return { name: key, kind: :enum, names: kind } if kind.is_a?(Array)

      { name: key, kind: UI::Theme::Kinds.base(kind), optional: UI::Theme::Kinds.optional?(kind) }
    end

    def preview_menu
      holder = Scene.objects.find { |object| object.get_component(GameMenu) }
      holder ? holder.get_component(GameMenu) : menu_on_camera
    end

    # (Closed until shown: a menu that opened its title screen as it starts would cover the one asked for.)
    def menu_on_camera
      camera = Camera.main
      raise ArgumentError, "the scene has no camera to hold a menu" unless camera

      camera.add_component(GameMenu, start_open: false)
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :menu_settings, :keys_as_texts, :schema_keys, :schema_key, :preview_menu, :menu_on_camera
  end
end
