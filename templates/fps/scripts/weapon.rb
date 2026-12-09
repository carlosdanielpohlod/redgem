# The player's blaster: fire (the left mouse button, or the gamepad's right trigger or bumper) shoots
# while it is held, as fast as the blaster fires, until the magazine is empty; R (or the gamepad's
# X) reloads, as does an empty magazine. The shot is judged by the host (see Combat); here it only
# shows and sounds: the blaster kicks, the camera shakes a little, the muzzle flashes.
class Weapon < Behaviour
  FIRE_INTERVAL = 0.11     # seconds between shots
  MAGAZINE = 24
  RELOAD_SECONDS = 1.6
  KICK_DEGREES = 3.0       # the blaster tips up as it fires ...
  KICK_RECOVERY = 12.0     # ... and settles back this many times its kick a second
  SHAKE = 0.08
  MUZZLE_AHEAD = 0.6       # meters in front of the eyes the flash shows, if the gun marks no muzzle
  VIEW_BLASTER = "ViewBlaster".freeze
  MUZZLE = "Muzzle".freeze  # an object under the view gun at its muzzle, where the flash shows (if any)
  HELD = Vector3.new(0, 180, 0) # the view blaster's turn in the eyes' hand: its barrel ahead
  TRIGGER_PULLED = 0.5     # how far the gamepad's right trigger is pulled to fire

  attr_reader :rounds

  def start
    @rounds = MAGAZINE
    @next_shot = 0.0
    @kick = 0.0
    @blaster = find(VIEW_BLASTER)
    @muzzle = @blaster && socket_under(@blaster)
    @blaster_rest = HELD
  end

  def update(dt)
    return if dt.zero?

    settle(dt)
    refill if reloaded?
    act unless player.nil? || dead?
  end

  def reloading? = !@reloaded_at.nil? && Time.elapsed < @reloaded_at

  # A reload just ended: the magazine is full from this frame on.
  def reloaded? = !@reloaded_at.nil? && Time.elapsed >= @reloaded_at

  # Full again (a new round gives everyone a full magazine).
  def refill
    @rounds = MAGAZINE
    @reloaded_at = nil
  end

  private

  def player = get_component(FpsPlayer)

  def act
    reload if reload_wanted?
    shoot if firing? && ready?
  end

  def reload_wanted? = Input.action_pressed?(:reload) || @rounds.zero?

  def dead? = get_component(Health)&.dead? || false

  def firing? = Input.action?(:fire) || Input.gamepad_axis(:right_trigger) > TRIGGER_PULLED

  def ready? = !reloading? && @rounds.positive? && Time.elapsed >= @next_shot

  def shoot
    @rounds -= 1
    @next_shot = Time.elapsed + FIRE_INTERVAL
    Combat.fire(Arena.my_key, player.eye_position, player.aim)
    show_shot
  end

  def show_shot
    @kick = KICK_DEGREES
    Audio.play(:shot)
    Camera.shake(SHAKE)
    Impacts.flash(muzzle, player.aim)
  end

  # Where the world shows the view gun's muzzle (the view gun is drawn through its own lens).
  def muzzle
    return player.eye_position + player.aim * MUZZLE_AHEAD if @muzzle.nil?

    Camera.from_view_model(@muzzle.transform.position)
  end

  # The view gun's muzzle socket, anywhere under it (nil if it marks none).
  def socket_under(object)
    object.children.each do |child|
      found = child.name == MUZZLE ? child : socket_under(child)
      return found if found
    end
    nil
  end

  def reload
    return if reloading? || @rounds == MAGAZINE

    @reloaded_at = Time.elapsed + RELOAD_SECONDS
    Audio.play(:reload)
  end

  def settle(dt)
    return if @blaster.nil?

    @kick = [@kick - @kick * KICK_RECOVERY * dt, 0.0].max
    @blaster.transform.local_rotation = @blaster_rest + Vector3.new(@kick, 0, 0)
  end
end
