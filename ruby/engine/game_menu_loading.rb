# The loading screen a scene read in the background shows (Game.load_scene_async, and the menu's
# Restart), unless the game draws its own (Game.on_loading): the scene's name, a bar that fills as
# the load goes on (Game.loading_progress), the engine's "Loading…" text and dots that keep moving,
# over the menus' background, logo and footer. It is drawn with the menus' theme (GameMenu.theme),
# then game.json's "menu": {"screens": {"loading": {...}}}, then LoadingScreen.theme =, each over
# the last. Where its things sit and how large they are is the theme's loading section; the bar's
# track is colors.track, its fill colors.accent, the name colors.heading in the heading font:
#
#   GameMenu::LoadingScreen.theme = { loading: { bar_width: 600, spinner: nil }, colors: { accent: :gold } }
#
# A scene's name is shown as the game's text "scenes.<name>" when it has one (see I18n), else as it is.
class GameMenu < Behaviour
  class LoadingScreen
    SCREEN = "loading".freeze   # its name among game.json's menu screens
    SCENE_TEXTS = "scenes.".freeze
    DOTS = 3                    # of the spinner, one lit at a time
    DOT_GAP_SHARE = 1.0         # of a dot's size, between two dots

    class << self
      # The game's changes to how its loading screen looks (a layer, see UI::Theme); nil takes them
      # away. Raises an ArgumentError that says what is wrong with a key or a value.
      def theme=(changes)
        @theme_layer = UI::Theme.read!(changes)
        UI::Theme.changed
      end

      def theme_layer = @theme_layer ||= {}

      # The theme it is drawn with (a UI::Theme), made again only when a layer changed.
      def theme
        return @theme.last if @theme&.first == UI::Theme.version

        @theme = [UI::Theme.version, GameMenu.theme.merged(own_layer)]
        @theme.last
      end

      # Draws it for this frame (`delta`: the seconds since the last, as the game's time is frozen).
      def draw(delta) = instance.draw(delta)

      def instance = @instance ||= new

      # What a scene is called on the screen: its text in the game's language, else its name.
      def shown_name(scene)
        key = "#{SCENE_TEXTS}#{scene}"
        text = I18n.t(key)
        text == key ? scene.to_s : text
      end

      # game.json's layer for it, then the script's.
      def own_layer = UI::Theme.merge(GameMenu.game_menu[:screens][SCREEN] || {}, theme_layer)
    end

    def initialize
      @look = Look.new(self)
      @seconds = 0.0
    end

    # A size of the theme's, as it is drawn on this screen (see GameMenu#scale).
    def scaled(size) = (size * GameMenu.screen_scale).to_i

    def draw(delta)
      follow_scene
      @seconds += delta
      UI.with_theme(LoadingScreen.theme) do
        @look.backdrop(nil)
        draw_page(UI.theme)
      end
    end

    # The box of its bar, filled or not: {x:, y:, width:, height:}.
    def bar_box(theme = LoadingScreen.theme)
      loading = theme[:loading]
      width = scaled(loading[:bar_width])
      y = name_y(loading) + scaled(loading[:name_size]) + scaled(loading[:gap])
      { x: (UI.width - width) / 2, y: y, width: width, height: scaled(loading[:bar_height]) }
    end

    private

    # The scene it shows: the one loading, else the one loaded last (a network game holds the world
    # after this machine's load until the others have it). The dots start again for a new one.
    def follow_scene
      loading = Game.loading_scene
      return if loading.nil? || loading == @scene

      @scene = loading
      @seconds = 0.0
    end

    def draw_page(theme)
      draw_name(theme)
      box = bar_box(theme)
      draw_bar(theme, box)
      caption_y = box[:y] + box[:height] + scaled(theme[:loading, :gap])
      draw_caption(theme, caption_y)
      draw_dots(theme, caption_y + scaled(theme[:sizes, :caption]) + scaled(theme[:loading, :gap]))
    end

    def name_y(loading) = (UI.height * loading[:top]).to_i

    def draw_name(theme)
      return unless @scene

      UI.with_font(theme[:heading_font]) do
        UI.text(LoadingScreen.shown_name(@scene), x: UI.width / 2, y: name_y(theme[:loading]),
                                                  size: scaled(theme[:loading, :name_size]),
                                                  color: theme[:colors, :heading], align: :center)
      end
    end

    # The track, and over it as much of it as the load has done.
    def draw_bar(theme, box)
      radius = scaled(theme[:loading, :bar_radius])
      UI.rect(**box, color: theme[:colors, :track], alpha: theme[:colors, :track_alpha], radius: radius)
      filled = (box[:width] * Game.loading_progress.clamp(0.0, 1.0)).to_i
      fill = box.merge(width: filled)
      UI.rect(**fill, color: theme[:colors, :accent], radius: radius) if filled.positive?
    end

    def draw_caption(theme, y)
      UI.text(I18n.t("game.loading"), x: UI.width / 2, y: y, size: scaled(theme[:sizes, :caption]),
                                      color: theme[:colors, :caption], align: :center)
    end

    # Dots in a row under the text, one lit after the other (none when the theme has no spinner).
    def draw_dots(theme, y)
      size = theme[:loading, :spinner]
      return unless size

      side = scaled(size)
      step = side + (side * DOT_GAP_SHARE).to_i
      left = (UI.width - (step * DOTS) + step - side) / 2
      DOTS.times { |dot| draw_dot(theme, left + (dot * step), y, side, dot == lit_dot(theme)) }
    end

    def draw_dot(theme, x, y, side, lit)
      color = lit ? theme[:colors, :accent] : theme[:colors, :muted]
      UI.rect(x: x, y: y, width: side, height: side, color: color, radius: side / 2)
    end

    # The dot lit now: each takes its turn as the theme's spinner_seconds go round.
    def lit_dot(theme) = ((@seconds / theme[:loading, :spinner_seconds]) * DOTS).to_i % DOTS
  end
end
