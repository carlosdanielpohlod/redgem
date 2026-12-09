# This machine's player, seen through its eyes: the mouse looks around (it is caught while the game
# plays), WASD or the left stick walks the way the eyes look, Space jumps. Needs body = "character"
# on the object, the camera "Camera" (its eyes) under it and the player's soldier body under it too, which only
# the others see. In a game played together each machine moves its own player and shows it to the
# others (a NetworkSync it owns); a dead player stands still until the next round.
class FpsPlayer < Behaviour
  SPEED = 5.5               # meters a second
  JUMP_SPEED = 5.0
  LOOK_SPEED = 0.12         # degrees a pixel of mouse movement turns the eyes
  STICK_LOOK_SPEED = 160.0  # degrees a second the right stick turns them at full tilt
  MOST_PITCH = 85.0         # degrees up or down the eyes can look
  EYE = "Camera".freeze
  DEGREES_PER_RADIAN = 180.0 / Math::PI

  attr_reader :pitch

  def start
    @eye = find!(EYE)
    @pitch = 0.0
    @level = @eye.transform.local_rotation  # the eyes looking straight ahead
    Input.mouse_locked = true unless Network.server?
    Soldier.body_of(game_object)&.hide
  end

  def update(dt)
    return if dt.zero? || dead?

    look(turn(Input.mouse_dx, :look_x, dt), turn(Input.mouse_dy, :look_y, dt))
    walk(Vector3.new(Input.axis(:horizontal), 0, -Input.axis(:vertical)).clamped)
  end

  # Where the eyes are and the way they look, for a shot.
  def eye_position = @eye.transform.position

  def aim = @eye.transform.forward

  # Turns the body and the eyes to look at a point.
  def look_at(point)
    to = point - eye_position
    transform.rotation = Vector3.new(0, heading_of(to), 0)
    pitch_to(Math.atan2(to.y, to.flat.length) * DEGREES_PER_RADIAN)
  end

  private

  def dead? = get_component(Health)&.dead? || false

  # Degrees to turn this frame: the mouse's move plus the stick's `axis`.
  def turn(mouse, axis, dt) = mouse * LOOK_SPEED + Input.axis(axis) * STICK_LOOK_SPEED * dt

  def look(yaw, pitch)
    transform.rotation = Vector3.new(0, heading_of(transform.forward) - yaw, 0)
    pitch_to(@pitch - pitch)
  end

  # The heading, in degrees, that faces along `direction`. (Read from the forward direction:
  # `rotation` reads back as (180, 180 - yaw, 180) past a quarter turn.)
  def heading_of(direction) = Math.atan2(-direction.x, -direction.z) * DEGREES_PER_RADIAN

  def pitch_to(degrees)
    @pitch = degrees.clamp(-MOST_PITCH, MOST_PITCH)
    @eye.transform.local_rotation = @level + Vector3.new(@pitch, 0, 0)
  end

  # `direction` is the stick's: x across, z forward (negative) and back, turned the way the body faces.
  def walk(direction)
    character.move(heading(direction) * SPEED)
    character.jump(JUMP_SPEED) if jumping?
  end

  def heading(direction)
    transform.forward.flat.normalized * -direction.z + transform.right.flat.normalized * direction.x
  end

  def jumping? = Input.action_pressed?(:jump) && character.grounded?
end
