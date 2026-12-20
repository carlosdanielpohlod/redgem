# The scene's animation clips, by the name they have in Blender. All of them play in a loop from
# the start; this is for the ones that should not: a door that opens once, a lift that waits.
#
#   Animation.stop(:DoorOpen)                 # in a scene script's setup: the door starts closed
#   Animation.play(:DoorOpen, loop: false)    # opens and stays open
#   Animation.play(:DoorOpen, loop: false, speed: -1.0)   # closes
module Animation
  NORMAL_SPEED = 1.0

  # Carries on from where the clip is; restart: true plays it from the beginning.
  def self.play(name, loop: true, speed: NORMAL_SPEED, restart: false)
    __play(name, loop, speed.to_f, restart)
  end
end

# One character's own animation: `game_object.animation`. A character is an object and what is
# under it, or a spawned copy as a whole. Until it is told to play something it follows the
# scene's clips like everything else.
#
#   animation.play(:Run, fade: 0.2)      # from whatever it was doing to running, over 0.2 s
#   animation.play(:Wave, loop: false)   # once, holding the last pose
#   animation.mix(:Limp, weight: 0.5)    # half of a second clip laid over all that
#   animation.follow_scene(fade: 0.3)    # back to what the level plays
class Animator
  NO_FADE = 0.0
  WHOLE = 1.0

  def initialize(game_object)
    @game_object = game_object
  end

  # Playing the clip it is already on carries on (restart: true starts it over). root_motion: true
  # lets this clip move the character (false stops it; see root_motion=).
  def play(name, loop: true, speed: Animation::NORMAL_SPEED, fade: NO_FADE, restart: false, root_motion: nil)
    @game_object.__animation_clip_root_motion(name, root_motion ? true : false) unless root_motion.nil?
    @game_object.__animation_play(name, loop, speed.to_f, fade.to_f, restart)
  end

  # Lays a second clip over what the character is doing, by `weight` (0 to 1). A clip that only
  # moves some bones (a wave of the arm) only changes those: the rest keeps walking.
  def mix(name, weight: WHOLE, loop: true, speed: Animation::NORMAL_SPEED)
    @game_object.__animation_mix(name, weight.to_f, loop, speed.to_f)
  end

  def unmix = @game_object.__animation_unmix
  def pause = @game_object.__animation_pause
  def follow_scene(fade: NO_FADE) = @game_object.__animation_follow_scene(fade.to_f)

  # The name of its own clip, or nil while it follows the scene's.
  def clip = @game_object.__animation_clip
  def playing? = @game_object.__animation_playing
  def time = @game_object.__animation_time
end

# Animation events and root motion.
#
#   animation.on(:Attack, at: 0.4) { |event| hit_what_is_ahead }   # 40% into the clip
#   animation.on(:Walk, seconds: 0.3) { Audio.play(:step) }
#   animation.on_marker(:footstep) { Audio.play(:step) }   # markers authored in Blender
#   animation.root_motion = true                           # its clips move the character
class Animator
  # Calls the block (with an Animation::Event) each time the clip passes a moment of it: at: from 0
  # (its start) to 1 (its end), or seconds: into it. Returns what off takes.
  def on(clip, at: nil, seconds: nil, &block)
    needs_a_block(block)
    remember(@game_object.__animation_listen_at(clip, moment(clip, at, seconds)), block)
  end

  # Calls the block each time any of its clips passes a marker called `name` that the clip was
  # exported with (see the redgem_events custom property in animation.md).
  def on_marker(name, &block)
    needs_a_block(block)
    remember(@game_object.__animation_listen_marker(name), block)
  end

  def off(listener)
    @game_object.__animation_unlisten(listener)
    listeners.delete(listener)
    nil
  end

  # Whether all its clips move the character by their root's motion (play's root_motion: picks clips).
  def root_motion=(enabled)
    @game_object.__animation_set_root_motion(enabled ? true : false)
  end

  def root_motion? = @game_object.__animation_root_motion

  def __fire(listener, event)
    listeners[listener]&.call(event)
  end

  private

  def listeners = @listeners ||= {}

  def needs_a_block(block)
    raise ArgumentError, "an animation event needs a block" unless block
  end

  def remember(listener, block)
    listeners[listener] = block
    listener
  end

  def moment(clip, at, seconds)
    raise ArgumentError, "an animation event takes either at: or seconds:" unless at.nil? ^ seconds.nil?

    seconds.nil? ? at.to_f : share_of(clip, seconds.to_f)
  end

  def share_of(clip, seconds)
    length = Animation.duration(clip)
    raise ArgumentError, "seconds: must be from 0 to #{length} (the clip's length), not #{seconds}" unless
      seconds.between?(0.0, length)

    length.positive? ? seconds / length : 0.0
  end
end

module Animation
  # What the block of an animation event is given (Animator#on): the object that listened, the
  # clip, the marker's name (nil for a moment the script named) and where in the clip it is, 0 to 1.
  class Event
    attr_reader :game_object, :clip, :name, :at

    def initialize(game_object, clip, name, at)
      @game_object = game_object
      @clip = clip
      @name = name
      @at = at
    end
  end
end

class GameObject
  def animation = @animation ||= Animator.new(self)

  def __animation_event(listener, clip, name, at)
    animation.__fire(listener, Animation::Event.new(self, clip, name, at))
  end
end

# A character's head turned toward something, on top of what its clips do (the engine's bone aim).
class Animator
  HEAD = "Head".freeze     # the bone look_at turns unless told
  LOOK_ANGLE = 60.0        # degrees: the most the bone turns off its pose
  PREFIX_SEPARATOR = ":".freeze   # "mixamorig:Head" is a "Head"
  FEET = %w[LeftFoot RightFoot].freeze  # what plant_feet puts on the ground unless told
  STEP = 0.45              # meters: how far up or down a foot finds the ground
  TILT = 35.0              # degrees: the most a foot leans to a slope
  EYE_HEIGHT = 1.6         # meters above an object's origin look_at looks at: someone's eyes

  # Turns a bone (a name, or the object; the head unless said) toward a point, or an object's eyes
  # (EYE_HEIGHT above its origin), at most max_angle degrees off the pose its clips give it, easing
  # in. It holds there until look_away; call it every frame to follow something that moves. The
  # bone's forward is the way the character faces when it starts.
  def look_at(target, bone: HEAD, max_angle: LOOK_ANGLE)
    point = target.is_a?(Vector3) ? target : target.transform.position + Vector3.up * EYE_HEIGHT
    @game_object.__look_at(bone_of(bone), point, Float(max_angle))
  end

  # The bone goes back to its pose, easing out.
  def look_away(bone: HEAD) = @game_object.__look_away(bone_of(bone))

  # Whether a bone is turned toward something (or on its way back).
  def looking?(bone: HEAD) = @game_object.__looking(bone_of(bone))

  # Puts a hand or a foot (a name, or the object) on a point, or on an object it then follows as
  # that moves (a grip on a rifle, a steering wheel's rim), by bending the two bones over it, on top
  # of the pose its clips give them. It eases in, and holds until let_go.
  #   pole:     a point its elbow or knee bends toward; without one, it bends the way its pose does
  #   rotation: the hand's own, in the world (degrees); without one, it keeps its pose's
  #   weight:   how far from its pose (0) to the target (1) it goes
  def reach(target, bone:, pole: nil, rotation: nil, weight: WHOLE)
    @game_object.__reach(bone_of(bone), target, pole, rotation, Float(weight))
  end

  # The limb goes back to its pose, easing out.
  def let_go(bone:) = @game_object.__let_go(bone_of(bone))

  # Whether a hand or a foot reaches for something (or is on its way back).
  def reaching?(bone:) = @game_object.__reaching(bone_of(bone))

  # From now on each foot finds the ground under it by itself, on a ramp, on stairs or on a rock:
  # it goes as far up or down from its clips' pose as the ground there is from where the character
  # stands, and the hips sink so that the lower foot gets there. Off the ground, the clips' pose is
  # left as it is.
  #   bones:  the feet (names, or the objects), each with two bones over it
  #   step:   how far up or down a foot looks for the ground, in meters
  #   tilt:   how far it leans to a slope, in degrees
  #   sole:   the height of the soles over this object's origin; without one, the bottom of its
  #           body (its capsule), or the origin itself
  #   layers: the collision layers that are ground; every one unless told
  def plant_feet(bones: FEET, step: STEP, tilt: TILT, sole: nil, layers: nil)
    feet = bones.map { |bone| bone_of(bone) }
    @game_object.__plant_feet(feet, Float(step), Float(tilt), sole && Float(sole), layers && [layers].flatten)
  end

  # The feet go back to the clips' pose, easing out.
  def lift_feet = @game_object.__lift_feet

  # Whether the feet find the ground by themselves (or are on their way back).
  def feet_planted? = @game_object.__feet_planted

  # The object under the character with that name (or that name after a rig's "prefix:"), or nil.
  def bone(name)
    name = name.to_s
    parts = @game_object.children.dup
    until parts.empty?
      part = parts.shift
      return part if Animator.bone_named?(part.name, name)

      parts.concat(part.children)
    end
  end

  def bone!(name) = bone(name) || raise(ArgumentError, "#{@game_object.name} has no bone named #{name}")

  def self.bone_named?(part, name) = part == name || part.end_with?("#{PREFIX_SEPARATOR}#{name}")

  private

  # A bone given by its object, or by its name (found once, while it lasts).
  def bone_of(given)
    return given if given.is_a?(GameObject)

    found = (@bones ||= {})[given.to_s]
    found&.alive? ? found : @bones[given.to_s] = bone!(given)
  end
end
