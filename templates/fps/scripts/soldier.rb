# A soldier's body: the animated character of the prefabs/soldier_<team>.glb files. It carries hit
# boxes under its bones (so a shot can tell a head from a leg), runs when it moves, stands when it
# does not, and falls when its fighter dies. The fighter's capsule (the player's or the bot's) or
# its NetworkSync moves it; this only shows it.
class Soldier < Behaviour
  LAYER = "hitbox".freeze
  # Hit boxes by bone: the part of the body each stands for, and its size and place (meters).
  HITBOXES = {
    "Head" => { region: :head, shape: :sphere, size: 0.24, offset: [0, 0.1, 0] },
    "UpperChest" => { region: :chest, size: [0.42, 0.3, 0.26] },
    "Spine" => { region: :belly, size: [0.36, 0.26, 0.24] },
    "LeftArm" => { region: :arm, shape: :capsule, size: [0.11, 0.3, 0.11], offset: [0, 0.14, 0] },
    "RightArm" => { region: :arm, shape: :capsule, size: [0.11, 0.3, 0.11], offset: [0, 0.14, 0] },
    "LeftUpLeg" => { region: :leg, shape: :capsule, size: [0.14, 0.42, 0.14], offset: [0, 0.2, 0] },
    "RightUpLeg" => { region: :leg, shape: :capsule, size: [0.14, 0.42, 0.14], offset: [0, 0.2, 0] },
    "LeftLeg" => { region: :leg, shape: :capsule, size: [0.12, 0.42, 0.12], offset: [0, 0.2, 0] },
    "RightLeg" => { region: :leg, shape: :capsule, size: [0.12, 0.42, 0.12], offset: [0, 0.2, 0] }
  }.freeze
  CLIP_PREFIX = "prefabs/soldier_%<team>s.glb::".freeze # its clips are named after its file
  RUN_SPEED = 1.0      # meters a second from which it runs
  FADE = 0.15          # seconds one clip takes to give way to the next
  SHOOT_SECONDS = 0.25 # how long a shot's clip shows over the run

  attr_reader :hitboxes

  # The hit boxes of the soldier body under `object` (a capsule, or the body itself).
  def self.hitboxes_of(object) = body_of(object)&.hitboxes || []

  # The soldier body of a capsule (its child), or of itself.
  def self.body_of(object)
    object.get_component(Soldier) || object.children.map { |child| child.get_component(Soldier) }.compact.first
  end

  # Whether a hit box is one of the soldier body under `object`.
  def self.hangs_from?(hitbox, object) = hitboxes_of(object).include?(hitbox)

  def start
    @hitboxes = Hitboxes.build(game_object, HITBOXES, layer: LAYER)
    @last = transform.position
    @dead = false
    play(:Idle)
  end

  def update(dt)
    return if dt.zero? || @dead

    speed = (transform.position - @last).flat.length / dt
    @last = transform.position
    play(@shot_until && Time.elapsed < @shot_until ? :Shoot : running_or_idle(speed))
  end

  # It fired: the shooting clip shows for a moment.
  def fired = (@shot_until = Time.elapsed + SHOOT_SECONDS)

  def die
    @dead = true
    @playing = :Death
    animation.play(clip(:Death), loop: false, fade: FADE)
  end

  def revive
    @dead = false
    play(:Idle)
  end

  # Hides the body from its own player's eyes (its hit boxes stay).
  def hide = each_part(game_object) { |part| part.visible = false }

  private

  def running_or_idle(speed) = speed > RUN_SPEED ? :Run : :Idle

  def play(name)
    return if @playing == name

    @playing = name
    animation.play(clip(name), loop: true, fade: FADE)
  end

  def clip(name) = format(CLIP_PREFIX, team: prop(:team, Teams::RED)) + name.to_s

  def each_part(object, &block)
    block.call(object)
    object.children.each { |child| each_part(child, &block) }
  end
end
