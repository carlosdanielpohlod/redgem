# The two teams, red and blue, and who is on which. A player's team follows from its machine's id
# (the first player, the host unless it is a dedicated server, and every other machine after it
# are red, the rest blue), so every machine agrees without saying it; the bot is blue. Each team
# starts a round on its own spawn points (the objects tagged "spawn" whose "team" property names it).
module Teams
  RED = :red
  BLUE = :blue
  ALL = [RED, BLUE].freeze
  FIRST_ID = 1          # the host's id; offline, this machine counts as the host
  SPAWN_TAG = :spawn
  FEET = 0.9            # how far above a spawn point a capsule's middle stands (it is 1.8 m tall)

  # The team of the player on the machine of that id.
  def self.of_id(id) = (id - first_player).even? ? RED : BLUE

  # The id of the first player: the host's, or the next when the host is a dedicated server.
  def self.first_player = host_plays? ? FIRST_ID : FIRST_ID + 1

  def self.host_plays?
    return !Network.server? if Network.host? || !Network.online?

    Network.players.include?(FIRST_ID)
  end

  def self.other(team) = team == RED ? BLUE : RED

  # This machine's player's key offline (online it is its machine's id's).
  def self.offline_key = "#{Combat::HERO_PREFIX}#{FIRST_ID}"

  # This machine's id, offline too.
  def self.my_id = Network.online? ? Network.id : FIRST_ID

  # The spawn points of a team, in order of their names.
  def self.spawns(team)
    Scene.find_all(SPAWN_TAG).select { |point| point.props[:team].to_s == team.to_s }.sort_by(&:name)
  end

  # Puts a body on the `index`th spawn point of its team (around, when there are more players),
  # facing the way the point faces.
  def self.place(body, team, index)
    points = spawns(team)
    return if points.empty?

    point = points[index % points.size]
    body.transform.position = point.transform.position + Vector3.new(0, FEET, 0)
    body.transform.rotation = point.transform.rotation
  end

  # Where a player of that id starts: its team's points, in the order of the ids on that team.
  def self.place_player(body, id) = place(body, of_id(id), (id - first_player) / ALL.size)
end
