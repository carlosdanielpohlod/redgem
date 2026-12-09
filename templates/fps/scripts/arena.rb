# Who fights in the yard. This machine's player (the "Player" capsule) and the bot are in the scene;
# every other player is a copy of its team's soldier ("SoldierRed" or "SoldierBlue") that goes
# where that player's machine says. Each takes part in the fight (see Combat) under its key, on
# every machine, so each can show the others' hits and health.
class Arena < Behaviour
  PLAYER = "Player".freeze
  BOT = "Bot".freeze
  SOLDIERS = { Teams::RED => "SoldierRed", Teams::BLUE => "SoldierBlue" }.freeze

  # This machine's player's key.
  def self.my_key = "#{Combat::HERO_PREFIX}#{Teams.my_id}"

  def self.key_of(id) = "#{Combat::HERO_PREFIX}#{id}"

  def self.instance = Scene.find!("Game").get_component(Arena)

  # The other players' copies, by their machines' ids.
  attr_reader :others

  def start
    @others = {}
    Combat.start
    Health.listen
    follow_the_players
    take_part(self.class.my_key, my_player)
    take_part(Combat::BOT_KEY, find!(BOT))
    enter if Network.online?
  end

  # This machine's player, or nil on a dedicated server (which has none).
  def my_player = Network.server? ? nil : find(PLAYER)

  def bot = find!(BOT)

  private

  def follow_the_players
    Network.on_connect { enter }
    Network.on_join { |peer| add_other(peer) }
    Network.on_leave { |peer| remove_other(peer) }
    Network.on_disconnect { leave }
  end

  def take_part(key, body)
    return if body.nil?

    health = body.get_component(Health) || body.add_component(Health)
    health.on_death { |_by| Soldier.body_of(body)&.die } if health.key.nil?
    health.key = key
    Combat.join(key, body, health)
  end

  # In a game: this machine's player stands on its team's spawn and is shown to the others, and
  # the host moves the bot for everyone.
  def enter
    rekey_my_player
    @online_key = self.class.my_key
    sync(my_player, Teams.my_id, self.class.my_key)
    sync(bot, Teams::FIRST_ID, Combat::BOT_KEY)
    Network.players.each { |peer| add_other(peer) }
    Match.instance&.restart if Network.host?  # a new match, on the network's clock
  end

  # (Offline it was the host's key; online it is its machine's.)
  def rekey_my_player = rekey(Teams.offline_key, self.class.my_key)

  def rekey(old_key, new_key)
    player = my_player
    return if player.nil? || old_key == new_key

    Combat.leave(old_key)
    take_part(new_key, player)
    Teams.place_player(player, Teams.my_id)
  end

  def sync(body, owner, key)
    return if body.nil?

    sync = body.get_component(NetworkSync) || body.add_component(NetworkSync)
    sync.assign(owner: owner, key: key)
  end

  def add_other(peer)
    return if @others[peer] || peer == Network.id

    copy = Scene.spawn(SOLDIERS[Teams.of_id(peer)], physics: false, name: self.class.key_of(peer))
    copy.add_component(NetworkSync, owner: peer, key: self.class.key_of(peer))
    take_part(self.class.key_of(peer), copy)
    @others[peer] = copy
  end

  def remove_other(peer)
    Combat.leave(self.class.key_of(peer))
    @others[peer]&.destroy
    @others = @others.reject { |other, _copy| other == peer }
  end

  # The game is over: alone again, against the bot, under the offline key.
  def leave
    @others.each_key { |peer| remove_other(peer) }
    rekey(@online_key, Teams.offline_key) if @online_key
    @online_key = nil
    Match.instance&.restart
  end
end
