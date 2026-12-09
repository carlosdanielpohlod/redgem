# How much a fighter can still take. The host (or the machine playing alone) decides it: it takes
# the damage of each hit and tells every machine what is left, and a fighter at 0 is dead until
# the next round heals everyone.
#
#   health.take(34, attacker: "bot")   # on the host
#   health.hp                           # everywhere
#   health.on_death { |killer| ... }    # everywhere, once a death
class Health < Behaviour
  MAX = 100
  CHANGED = :health   # the host's word of a fighter's new health: { key:, hp:, by: }

  attr_reader :hp
  attr_accessor :key  # the fighter's key (see Combat)

  def self.listen
    Network.on(CHANGED) { |said, _from, _time| Combat.fighter(said[:key])&.[](:health)&.set(said[:hp], said[:by]) }
  end

  def initialize
    super
    @hp = MAX
    @death_listeners = []
  end

  def dead? = @hp <= 0

  def alive? = !dead?

  # |killer| (the key of who killed it) as it dies.
  def on_death(&block) = @death_listeners << block

  # On the host: takes `amount` of damage from the fighter `by`.
  def take(amount, attacker:)
    return if dead?

    set([@hp - amount, 0].max, attacker)
    Network.emit(CHANGED, { key: key, hp: @hp, by: attacker }) if Network.online?
  end

  # Back to full health, everywhere (each machine heals everyone as a round starts).
  def heal = (@hp = MAX)

  def set(points, attacker)
    was_alive = alive?
    @hp = points
    @death_listeners.each { |listener| listener.call(attacker) } if was_alive && dead?
  end
end
