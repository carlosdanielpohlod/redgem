# What the player reads while fighting: a crosshair that marks each hit it lands (red for a head
# shot), its health and rounds left, both teams' scores with the round and its clock, and who won a
# round as it ends.
class Hud < Behaviour
  CROSS = 10               # pixels each arm of the crosshair reaches from the middle
  CROSS_GAP = 4
  CROSS_WIDTH = 2
  MARK_SECONDS = 0.25      # how long a hit marker shows
  MARGIN = 24
  TEXT = 28
  BIG_TEXT = 56
  BAR_WIDTH = 220
  BAR_HEIGHT = 14
  SECONDS_PER_MINUTE = 60
  HALF = 0.5
  TEAM_COLORS = { Teams::RED => [230, 70, 60], Teams::BLUE => [70, 140, 235] }.freeze
  HEAD = "head".freeze
  SHADE = 140              # how opaque the health bar's background is
  WINNER_LIFT = 2          # big lines above the middle the round's winner shows
  NEUTRAL = [255, 255, 255].freeze

  def start
    Combat.on_hit { |hit| marked(hit) if hit[:shooter] == Arena.my_key }
  end

  def update(_dt)
    draw_score
    draw_winner
    player = Arena.instance.my_player
    return if player.nil?

    draw_crosshair
    draw_health(player.get_component(Health))
    draw_rounds(player.get_component(Weapon))
  end

  private

  def marked(hit)
    @marked_until = Time.elapsed + MARK_SECONDS
    @head_shot = hit[:region] == HEAD
  end

  def middle = [UI.width * HALF, UI.height * HALF]

  def draw_crosshair
    x, y = middle
    color = crosshair_color
    length = CROSS - CROSS_GAP
    half = CROSS_WIDTH * HALF
    UI.rect(x: x - CROSS, y: y - half, width: length, height: CROSS_WIDTH, color: color)
    UI.rect(x: x + CROSS_GAP, y: y - half, width: length, height: CROSS_WIDTH, color: color)
    UI.rect(x: x - half, y: y - CROSS, width: CROSS_WIDTH, height: length, color: color)
    UI.rect(x: x - half, y: y + CROSS_GAP, width: CROSS_WIDTH, height: length, color: color)
  end

  def marking? = !@marked_until.nil? && Time.elapsed < @marked_until

  # White, yellow for a moment after a hit, red after a head shot.
  def crosshair_color
    return :white unless marking?

    @head_shot ? :red : :yellow
  end

  def draw_health(health)
    return if health.nil?

    y = UI.height - MARGIN - BAR_HEIGHT
    UI.rect(x: MARGIN, y: y, width: BAR_WIDTH, height: BAR_HEIGHT, color: :black, alpha: SHADE)
    UI.rect(x: MARGIN, y: y, width: BAR_WIDTH * health.hp / Health::MAX, height: BAR_HEIGHT, color: :green)
    UI.text(I18n.t("hud.health", hp: health.hp), x: MARGIN, y: y - TEXT - CROSS_GAP, size: TEXT)
  end

  def draw_rounds(weapon)
    return if weapon.nil?

    said = weapon.reloading? ? I18n.t("hud.reloading") : I18n.t("hud.rounds", rounds: weapon.rounds)
    UI.text(said, x: UI.width - MARGIN, y: UI.height - MARGIN - TEXT, size: TEXT, align: :right)
  end

  def draw_score
    text = I18n.t("hud.score", red: Match.score(Teams::RED), blue: Match.score(Teams::BLUE),
                               round: GameVariables[:round] || 0, clock: clock)
    UI.text(text, x: UI.width * HALF, y: MARGIN, size: TEXT, align: :center)
  end

  def clock
    seconds = Match.seconds_left.ceil
    format("%<minutes>d:%<seconds>02d", minutes: seconds / SECONDS_PER_MINUTE, seconds: seconds % SECONDS_PER_MINUTE)
  end

  def team_name(team) = team == Teams::RED ? I18n.t("hud.team.red") : I18n.t("hud.team.blue")

  def draw_winner
    winner = GameVariables[:winner]
    return if winner.nil?

    said = winner == Match::DRAW ? I18n.t("hud.draw") : I18n.t("hud.won", team: team_name(winner.to_sym))
    color = TEAM_COLORS.fetch(winner.to_sym, NEUTRAL)
    UI.text(said, x: UI.width * HALF, y: UI.height * HALF - BIG_TEXT * WINNER_LIFT, size: BIG_TEXT, align: :center,
                  color: color)
  end
end
