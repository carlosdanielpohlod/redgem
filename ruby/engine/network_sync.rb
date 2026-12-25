# The objects kept in step on this machine, by the key each goes by on the network.
module Network
  @synced = {}

  class << self
    # The object goes by `key` on the network from now on. A key is one object's: another one of
    # the scene going by it already is a mistake of the game's, refused, and so is one longer than
    # a pose can carry (Said::MAX_KEY_SIZE bytes).
    def __track(sync, key = sync.key)
      refuse_long(key, sync)
      refuse_taken(key, sync)
      __untrack(sync)
      @synced[key] = sync
      __forget_movement(key)   # a new object: the host checks its moves from where it next is
    end

    def __untrack(sync)
      return unless @synced[sync.key].equal?(sync)

      @synced.delete(sync.key)
      __forget_movement(sync.key)
    end

    # Any destroyed object: if it was spawned on the network, it is no longer, whether or not its
    # NetworkSync ever started (only a started one forgets it on its own).
    def __object_gone(object)
      return if @spawned.empty?

      key, entry = @spawned.find { |_key, spawned| spawned[:object] == object }
      forget_spawned(key, entry) if entry
    end

    # The object is gone for good. (Its key may be one a spawned object goes by too: only what was
    # spawned as this very object is forgotten with it.)
    def __forget(sync)
      __untrack(sync)
      entry = @spawned[sync.key]
      forget_spawned(sync.key, entry) if spawned_as?(entry, sync.game_object)
    end

    private

    def refuse_long(key, sync)
      return if key.bytesize <= Said::MAX_KEY_SIZE

      raise ArgumentError, "NetworkSync on #{sync.game_object.name.inspect}: the key #{key.inspect} is longer " \
                           "than #{Said::MAX_KEY_SIZE} bytes"
    end

    def refuse_taken(key, sync)
      holder = @synced[key]
      return unless holds_key?(holder, sync)

      raise ArgumentError, "NetworkSync on #{sync.game_object.name.inspect}: the key #{key.inspect} is " \
                           "#{holder.game_object.name.inspect}'s already (give each object its own)"
    end

    # Whether another object, still in the scene, goes by a key.
    def holds_key?(holder, sync) = holder && !holder.equal?(sync) && holder.game_object.alive?

    # Whether what is spawned under a key is that very object (nothing may be spawned under it).
    def spawned_as?(entry, object) = entry && entry[:object] == object

    # Whether an object is this machine's in a game: one the others have to hear about.
    def shared_by_me?(owner) = online? && owner == id

    def receive_sync(data, from, at = nil)
      return unless Said.placement?(data)

      sync = @synced[data[0]]
      sync&.__take_acked(data[4], from)
      sync&.__receive(data[1], data[2], from, data[3], at)
    end

    # A spawned object was destroyed here: when it was this machine's, the others lose it too.
    def forget_spawned(key, entry)
      @spawned.delete(key)
      __deliver(DESPAWN, [key], :all) if shared_by_me?(entry[:owner])
      note_despawned_away(key, entry[:owner])
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :refuse_long, :refuse_taken, :holds_key?, :spawned_as?, :shared_by_me?, :receive_sync, :forget_spawned
  end
end

# Keeps an object in the same place on every machine in the game: the machine that owns it moves
# it as usual, the others see it follow. Both sides need the object, with the same key. What the
# object's own animation does (game_object.animation: its clip, where it is in it, fades and mixes)
# goes along, so the others see the attack that goes with the lunge, from the same moment of it.
# Settings: owner (a peer's id; the host by default, right for the level's own moving things),
# key (what the object is called on the network; its name by default: one object's only, a second
# NetworkSync under a key taken already raises), interpolate (true by default: the others see it
# a moment behind, moving smoothly, see Snapshots; false: it closes in on the newest pose that
# arrived instead, sooner but jerkier), delay (seconds it is shown behind, always; unset: as short
# as the network allows), animation (true by default: its own animation is shown the same on the
# others; false leaves each machine's to its own scripts), send_hz (poses a second its owner sends,
# Network::MIN_SEND_HZ to Network::MAX_SEND_HZ; game.json's "network": {"send_hz": N} by default,
# else 20: Network.send_hz). Every machine needs the same send_hz for an object: the others expect
# its poses that often. authority (:owner by default; :host: the host moves it, from its owner's
# input commands, and every machine, the owner's too, follows the host's poses; see
# Network.take_input and acked_input).
#
#   player.add_component(NetworkSync, owner: Network.id, key: "hero-#{Network.id}")
#   return unless get_component(NetworkSync).mine?   # only the owner reads the keyboard
class NetworkSync < Behaviour
  SMOOTHING = 14.0        # how fast a watched object closes in on where it should be (per second), not interpolated
  SNAP_DISTANCE = 6.0     # meters: further than this from where it was, it jumps there
  FULL_TURN = 360.0
  HALF_TURN = 180.0
  AUTHORITIES = %w[owner host].freeze  # who moves it: its owner, or the host for its owner

  attr_writer :owner

  def owner = @owner ||= prop(:owner, Network::HOST).to_i
  # Whether its own animation goes along: known from the first pose that arrives, started or not.
  def animated? = prop(:animation, true)
  def key = @key ||= prop(:key, name).to_s
  # Poses a second the owner sends.
  def send_hz = @send_hz ||= __usable_send_hz(prop(:send_hz, Network.send_hz))

  # A send_hz setting as it is when it can be used. One out of the limits is told of and kept within
  # them; one that is not a number is told of, and the game's rate stands in for it.
  def __usable_send_hz(wanted)
    return wanted.to_f if __send_hz_usable?(wanted)

    Debug.warn("#{name}: NetworkSync send_hz #{wanted.inspect} is not a number from " \
               "#{Network::MIN_SEND_HZ} to #{Network::MAX_SEND_HZ}")
    wanted.is_a?(Numeric) ? wanted.to_f.clamp(Network::MIN_SEND_HZ, Network::MAX_SEND_HZ) : Network.send_hz.to_f
  end

  # Who moves the object: :owner (by default), or :host, from its owner's input commands.
  def authority = @authority ||= __usable_authority(prop(:authority, :owner))
  def host_driven? = authority == :host

  # An authority setting as it is when it can be used: one that is neither is told of, and the
  # owner moves it.
  def __usable_authority(wanted)
    return wanted.to_sym if AUTHORITIES.include?(wanted.to_s)

    Debug.warn("#{name}: NetworkSync authority #{wanted.inspect} is not :owner or :host")
    :owner
  end

  def __send_hz_usable?(wanted) = wanted.is_a?(Numeric) && wanted.between?(Network::MIN_SEND_HZ, Network::MAX_SEND_HZ)
  # Seconds between two of them.
  def send_interval = 1.0 / send_hz
  # Out of a game, everything is this machine's to move (not while it reconnects: the others'
  # objects stay theirs).
  def mine? = !Network.__in_game? || owner == Network.id
  # Whether this machine moves it: its owner's, or the host's for one it drives (out of a game,
  # this machine's). The others follow its poses.
  def moves? = host_driven? ? !Network.__in_game? || Network.host? : mine?
  # The machine whose poses of it are believed.
  def mover = host_driven? ? Network::HOST : owner

  # On an object the host drives: the number of the owner's last input command the host applied,
  # as of the newest pose here (on the host: as of now). 0 before any.
  def acked_input = host_driven? && moves? ? Network.__applied_input(__commander) : @acked_input || 0
  # Whose input commands move it, where it is moved: this machine's for its own player (alone,
  # whatever its owner), else its owner's.
  def __commander = mine? ? Network.id : owner

  def start
    Network.__track(self)
    Physics.__lag_track(game_object)  # (the host keeps where it was a moment ago: Physics.rewind)
    @since_sent = 0.0
    watch_afresh
  end

  # Hands the object to another owner, under another name on the network if need be. Only on this
  # machine: the others need the same owner and name for it, by a message of the game's. A name
  # another object goes by is refused, and nothing changes.
  def assign(owner:, key: self.key)
    Network.__track(self, key.to_s)
    @owner = owner
    @key = key.to_s
    @acked_input = nil  # (another owner's commands, or under another key: counted afresh)
    watch_afresh
  end

  # Nothing heard of the object yet: what came from an owner before says nothing of the next.
  def watch_afresh
    @send_hz = @authority = nil  # (its settings may have changed since)
    @position = @rotation = nil  # (the acked input number stays: it never goes back)
    @snapshots = Snapshots.new(send_interval, prop(:delay)&.to_f) if prop(:interpolate, true)
  end

  def on_destroy = Network.__forget(self)

  # An angle part of the way to another, the short way round.
  def self.toward(from, to, share)
    from + ((to - from + HALF_TURN) % FULL_TURN - HALF_TURN) * share
  end

  # Whether its owner tells the others where it is: in a game, and not between two levels.
  def __sends? = Network.online? && !Network.changing_level?

  # Whether its owner's machine predicts it instead of following the host's poses (see
  # PredictedCharacter): set by that behaviour.
  attr_accessor :predicted

  # The newest pose its mover sent (where it was then), and how many have come: a script that
  # predicts it puts it back there when a new one comes.
  def __latest_position = @position
  def __poses_heard = @poses_heard || 0

  def update(dt)
    return follow_mover(dt) unless moves?
    return unless __sends?

    @since_sent += dt
    return if @since_sent < send_interval

    @since_sent %= send_interval  # (what is over goes to the next: a frame's length never slows the rate)
    send_pose
  end

  # The acked input number a pose of it came with: kept, on one the host drives, when it came from
  # the host.
  def __take_acked(acked, from)
    @acked_input = acked if host_ack?(acked, from)
  end

  # Where its mover says the object is, and what its animation does when that came along. Only the
  # mover is believed.
  # `at`: when the host passed the pose on (Network.time), when it says.
  def __receive(position, rotation, from, animation = nil, at = nil)
    return unless from == mover

    @position = Vector3[*position]
    @rotation = Vector3[*rotation]
    @poses_heard = __poses_heard + 1
    animation = nil unless animated?
    return take_animation(animation) unless @snapshots

    @snapshots.add(@position, @rotation, animation, at)
  end

  # The host did not believe a move of the object (Network.validate_movement): it is put back
  # where the host believes it is. Only the machine that moves it moves it back.
  def __corrected(position)
    transform.position = Vector3[*position] if moves?
  end

  # The host put the object there (Network.teleport): it is there at once. Its owner goes on from
  # there; the others watch it from there, with nothing of where it was before.
  def __placed(position)
    transform.position = position
    watch_afresh unless moves?
  end

  private

  def host_ack?(acked, from) = acked && host_driven? && from == mover

  # (What its owner predicts is placed by the prediction instead.)
  def follow_mover(dt) = (watch(dt) unless predicted)

  def send_pose = Network.__pose(key, transform.position, transform.rotation, (game_object if animated?), pose_ack)
  # (Only on what the host drives: the others' poses carry none.)
  def pose_ack = (acked_input if host_driven?)

  def watch(dt)
    return follow(dt) unless @snapshots

    @snapshots.advance(dt)
    take_animation(*@snapshots.due_animation)
    position, rotation = @snapshots.pose
    return unless position

    transform.position = position
    transform.rotation = rotation
    note_shown_at(@snapshots.shown_at)
  end

  # The host time the object is shown at now: what the others' shots at it were aimed at (see
  # Physics.rewind), on the host as on the machine that shows it.
  def note_shown_at(at)
    return unless at

    Network.__shown_at(at)
    Physics.__lag_shown(game_object, at)
  end

  # Does what the owner said its animation did, `late` seconds ago (shown as far behind as its pose).
  def take_animation(animation = nil, late = 0.0)
    return unless animation

    fade, weight, own, layer, graph = animation
    game_object.__animation_sync(fade, weight, own, layer, graph, late)
  end

  def follow(dt)
    return unless @position

    closer = [SMOOTHING * dt, 1.0].min
    transform.position = position_closer(closer)
    transform.rotation = rotation_closer(closer)
  end

  # Part of the way to where the owner says it is; all the way when it fell too far behind.
  def position_closer(share)
    here = transform.position
    here.distance_to(@position) > SNAP_DISTANCE ? @position : here.lerp(@position, share)
  end

  def rotation_closer(share)
    angles = transform.rotation.to_a.zip(@rotation.to_a)
    Vector3[*angles.map { |from, to| NetworkSync.toward(from, to, share) }]
  end
end
