# What an object may have besides its behaviours: where it is, and its body in the physics
# world. Instances are made by GameObject, never with new; the engine defines what they do.
class Transform
  def self.__new(id, serial)
    transform = allocate
    transform.instance_variable_set(:@id, id)
    transform.instance_variable_set(:@serial, serial)
    transform
  end

  DEGREES_PER_RADIAN = 180.0 / Math::PI

  def translate(offset)
    self.position = position + offset
  end

  # The heading it faces, in degrees about the vertical, from -180 to 180 (0 faces -Z, 90 faces -X):
  # what rotation = Vector3.new(0, yaw, 0) turns it back to. Unlike rotation.y, which past a
  # quarter turn reads back as (180, 180 - yaw, 180), it is the same however it was turned, and
  # looking up or down does not change it (it is read from its right side, which stays level).
  def yaw
    side = right
    Math.atan2(-side.z, side.x) * DEGREES_PER_RADIAN
  end

  def inspect = "#<Transform position=#{position} rotation=#{rotation}>"
end

# The body of a character: it walks on what is under it. To crouch, make its capsule shorter, and
# give it back its height to stand up (refused, with false, while something is over its head):
#   character.resize(height: 1.0, radius: 0.4)        # in fixed_update
# To go over its moves again from where it was (prediction): keep its state, put it back, and step
# it alone, once a fixed step, with nothing else moving and nothing it meets pushed or told of:
#   saved = character.state                           # {position:, velocity:, grounded:}
#   character.state = saved
#   character.simulate(Time.fixed_delta, move: direction * speed, jump: (JUMP if jumped))
class CharacterController
  def self.__new(id, serial)
    controller = allocate
    controller.instance_variable_set(:@id, id)
    controller.instance_variable_set(:@serial, serial)
    controller
  end

  def resize(height:, radius:)
    __resize(height, radius)
  end

  # Puts the character back as a state says (see state): its position and velocity; what it stands
  # on is found again from there.
  def state=(state)
    __set_state(state.fetch(:position), state.fetch(:velocity))
  end

  # Steps the character alone by `seconds` (more than 0), moving at `move` (horizontal) and jumping
  # at `jump` speed when given, with nothing else moving, nothing it meets pushed and no contact
  # told: to go over a move again. What it was told for the next physics step stays for it.
  def simulate(seconds, move: Vector3.new(0, 0, 0), jump: nil)
    __simulate(seconds, move, !jump.nil?, jump.to_f)
  end
end

# The body of a dynamic or kinematic object (and of a vehicle's chassis). Forces act during the
# next physics step only: push every fixed_update to keep pushing.
#   rigidbody.add_force(Vector3.up * 30.0)                         # newtons, at the center of mass
#   rigidbody.add_force(Vector3.right * 10.0, at: transform.position + Vector3.up)   # also turns it
#   rigidbody.kinematic = true                                      # scripts move it from now on
class Rigidbody
  def self.__new(id, serial)
    body = allocate
    body.instance_variable_set(:@id, id)
    body.instance_variable_set(:@serial, serial)
    body
  end

  def add_force(force, at: nil)
    __add_force(force, at)
  end

  def dynamic? = !kinematic?

  def dynamic=(dynamic)
    self.kinematic = !dynamic
  end
end

# The light an object shines with. Its brightness, color and spot cone can change while playing.
#   every(0.05) { fire.light.intensity = 40 + rand * 20 }   # a flicker
#   fire.light.color = :orange                               # a name, or [r, g, b] from 0 to 255
#   lamp.light.set_cone(inner: 15, outer: 30)                # spot angles in degrees
class Light
  def self.__new(id, serial)
    light = allocate
    light.instance_variable_set(:@id, id)
    light.instance_variable_set(:@serial, serial)
    light
  end

  def color=(color)
    r, g, b = UI.rgb(color)
    __set_color(r.to_i, g.to_i, b.to_i)
  end

  def set_cone(inner:, outer:)
    __set_cone(inner, outer)
  end

  def inspect
    angles = cone_angles
    cone = angles ? " cone_angles=#{angles}" : ""
    "#<Light intensity=#{intensity} color=#{color}#{cone}>"
  end
end

# A car built in Blender: `body = "vehicle"` on the chassis, `wheel = true` on its wheel children.
class Vehicle
  def self.__new(id, serial)
    vehicle = allocate
    vehicle.instance_variable_set(:@id, id)
    vehicle.instance_variable_set(:@serial, serial)
    vehicle
  end

  # throttle and steering in -1..1 (positive steering turns right), brakes in 0..1.
  # The input stays applied until the next call.
  def drive(throttle: 0.0, steering: 0.0, brake: 0.0, handbrake: 0.0)
    __drive(throttle.to_f, steering.to_f, brake.to_f, handbrake.to_f)
  end

  def stop = drive(brake: 1.0)
end
