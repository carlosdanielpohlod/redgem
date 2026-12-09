# Rounds between the two teams. A round ends when one team has nobody left standing (the other
# wins it) or when its time is up (the team with more left standing wins it; as many is a draw).
# After a short pause the next one starts: everyone is healed, refilled and back on their team's
# spawn. The first team to win WINS_NEEDED rounds wins the match, and a new one starts.
#
# The host (or the machine playing alone) decides; the score and the clock are GameVariables, which
# every machine sees: round, score_red, score_blue, round_ends (Network.time), winner.
class Match < Behaviour
  ROUND_SECONDS = 120.0
  PAUSE_SECONDS = 4.0        # between two rounds
  WINS_NEEDED = 5
  DRAW = "draw".freeze
  ROUND_STARTS = :round      # the host's word that a round starts: every machine respawns its own

  def self.instance = Scene.find("Game")&.get_component(Match)

  # The team of a fighter, by its key.
  def self.team_of(key)
    return Teams::BLUE if key == Combat::BOT_KEY

    Teams.of_id(key.delete_prefix(Combat::HERO_PREFIX).to_i)
  end

  def self.score(team) = GameVariables["score_#{team}"] || 0

  def self.seconds_left = [(GameVariables[:round_ends] || 0) - Network.time, 0.0].max

  def start
    Network.on(ROUND_STARTS) { |_data, _from, _time| respawn }
    restart if Combat.judge?
  end

  def update(dt)
    return if dt.zero? || !Combat.judge? || paused?

    winner = round_winner
    finish(winner) if winner
  end

  # A new match: no score, and its first round.
  def restart
    GameVariables.replace(score_red: 0, score_blue: 0, round: 0)
    start_round
  end

  # The team still standing, DRAW, or nil while the round goes on.
  def round_winner
    standing = Teams::ALL.to_h { |team| [team, standing(team)] }
    fallen_winner(standing) || (time_up_winner(standing) if time_up?)
  end

  private

  def paused? = !GameVariables[:winner].nil?

  def time_up? = self.class.seconds_left <= 0

  # DRAW when nobody stands, the other team when one team has nobody standing, else nil.
  def fallen_winner(standing)
    return DRAW if standing.values.all?(&:zero?)

    Teams.other(standing.key(0)) if standing.value?(0)
  end

  def standing(team)
    Combat.fighter_keys.count { |key| self.class.team_of(key) == team && Combat.fighter(key)[:health].alive? }
  end

  def time_up_winner(standing)
    return DRAW if standing[Teams::RED] == standing[Teams::BLUE]

    standing.max_by { |_team, count| count }.first
  end

  def finish(winner)
    GameVariables[:winner] = winner.to_s
    GameVariables["score_#{winner}"] = self.class.score(winner) + 1 unless winner == DRAW
    after(PAUSE_SECONDS) { match_won? ? restart : start_round }
  end

  def match_won? = Teams::ALL.any? { |team| self.class.score(team) >= WINS_NEEDED }

  def start_round
    GameVariables[:round] = (GameVariables[:round] || 0) + 1
    GameVariables[:round_ends] = Network.time + ROUND_SECONDS
    GameVariables[:winner] = nil
    Network.emit(ROUND_STARTS) if Network.online?
    respawn
  end

  # On every machine: everyone healed and standing again; this machine's player (and, deciding,
  # the bot) back on its spawn with a full magazine.
  def respawn
    Combat.fighter_keys.each { |key| revive(Combat.fighter(key)) }
    place_my_player(Arena.instance.my_player)
    Teams.place(Arena.instance.bot, Teams::BLUE, 0) if Combat.judge?
  end

  def place_my_player(player)
    return if player.nil?

    Teams.place_player(player, Teams.my_id)
    player.get_component(Weapon)&.refill
  end

  def revive(fighter)
    fighter[:health].heal
    Soldier.body_of(fighter[:body])&.revive
  end
end
