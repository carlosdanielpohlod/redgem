# The bot: a blue soldier the host moves (everyone else sees it through its NetworkSync). It walks
# from spawn point to spawn point until it sees someone of the other team in front of it, with
# nothing between; then it stops, turns to them and, after a moment to react, fires, a little off
# each time. It goes after the last place it saw them when they hide. Needs body = "character".
class Bot < Behaviour
  SPEED = 3.2              # meters a second
  SIGHT = 40.0             # meters it sees to
  HALF_FOV = 60.0          # degrees either side of its forward it sees
  EYE = 0.6                # meters above its middle it looks from (1.5 above its feet)
  CHEST = 0.45             # meters above a capsule's middle it aims at
  TURN_SPEED = 300.0       # degrees a second
  REACTION = 0.6           # seconds from seeing someone to the first shot
  FIRE_INTERVAL = 0.35
  AIM_ERROR = 0.035        # how far off a shot goes, at most, per meter of aim
  REACHED = 0.8            # meters from a point that count as there
  STUCK_SECONDS = 1.5      # walking this long ...
  STUCK_DISTANCE = 1.0     # ... for less than this many meters means a wall is in the way: on to the next point
  HALF_TURN = 180.0
  FULL_TURN = 360.0
  DEGREES_PER_RADIAN = HALF_TURN / Math::PI
  LAYERS = %i[default hitbox].freeze

  attr_reader :target

  def start
    @route = Teams::ALL.flat_map { |team| Teams.spawns(team) }.map { |point| point.transform.position }
    @leg = 0
    @next_shot = 0.0
  end

  def update(dt)
    return if dt.zero? || !Combat.judge? || dead?

    @target = enemy_in_sight
    @target ? fight(dt) : walk_on(dt)
  end

  # A new round: no one seen yet, and the route from its start.
  def forget
    @last_seen = nil
    @spotted = nil
    @checked = nil
    @leg = 0
  end

  private

  def dead? = get_component(Health)&.dead? || false

  def eye = transform.position + Vector3.new(0, EYE, 0)

  def aim_point(body) = body.transform.position + Vector3.new(0, CHEST, 0)

  # The nearest fighter of the other team it can see, or nil.
  def enemy_in_sight
    enemies = Combat.fighter_keys.filter_map { |key| enemy_body(key) }
    seen = enemies.select { |body| sees?(body) }
    seen.min_by { |body| (body.transform.position - transform.position).length }
  end

  def enemy_body(key)
    fighter = Combat.fighter(key)
    fighter[:body] if Match.team_of(key) == Teams::RED && fighter[:health].alive?
  end

  def sees?(body)
    to = aim_point(body) - eye
    return false if to.length > SIGHT || angle_to(to) > HALF_FOV

    hit = Physics.raycast(eye, to.normalized, SIGHT, layers: LAYERS, ignore: Combat.see_through(Combat::BOT_KEY))
    !hit.nil? && Soldier.hangs_from?(hit[:object], body)
  end

  def angle_to(direction)
    flat = direction.flat.normalized
    Math.acos(flat.dot(transform.forward.flat.normalized).clamp(-1.0, 1.0)) * DEGREES_PER_RADIAN
  end

  def fight(dt)
    @last_seen = @target.transform.position
    @checked = nil # (standing to fight is not being stuck)
    character.move(Vector3.zero)
    turn_toward(@target.transform.position, dt)
    @next_shot = Time.elapsed + REACTION if @spotted.nil?
    @spotted = @target
    shoot if Time.elapsed >= @next_shot
  end

  def shoot
    @next_shot = Time.elapsed + FIRE_INTERVAL
    aim = (aim_point(@target) - eye).normalized + scatter
    Combat.fire(Combat::BOT_KEY, eye, aim.normalized)
  end

  def scatter = Vector3.new(either_way, either_way, either_way) * AIM_ERROR

  def either_way = rand * 2.0 - 1.0  # from -1 to 1

  # No one in sight: to where it last saw someone, or on along its route.
  def walk_on(dt)
    @spotted = nil
    goal = @last_seen || @route[@leg % @route.size]
    return arrived if (goal - transform.position).flat.length < REACHED || stuck?

    turn_toward(goal, dt)
    character.move(transform.forward.flat.normalized * SPEED)
  end

  def arrived
    @last_seen ? @last_seen = nil : @leg += 1
    @checked = nil
    character.move(Vector3.zero)
  end

  # Whether it has hardly moved for a while (checked every STUCK_SECONDS).
  def stuck?
    @checked ||= [Time.elapsed, transform.position]
    return false if Time.elapsed - @checked[0] < STUCK_SECONDS

    moved = (transform.position - @checked[1]).flat.length
    @checked = [Time.elapsed, transform.position]
    moved < STUCK_DISTANCE
  end

  def turn_toward(point, dt)
    to = (point - transform.position).flat
    return if to.length <= 0

    yaw = step_toward(yaw_of(transform.forward), yaw_of(to), TURN_SPEED * dt)
    transform.rotation = Vector3.new(0, yaw, 0)
  end

  # The heading, in degrees, that faces along `to`. (The heading is read from the forward
  # direction: `rotation` reads back as (180, 180 - yaw, 180) past a quarter turn.)
  def yaw_of(to) = Math.atan2(-to.x, -to.z) * DEGREES_PER_RADIAN

  # From `from` degrees toward `to`, by at most `most`, the short way round.
  def step_toward(from, to, most)
    turn = (to - from + HALF_TURN) % FULL_TURN - HALF_TURN
    from + turn.clamp(-most, most)
  end
end
