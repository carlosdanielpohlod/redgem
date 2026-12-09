# Shots, judged where the game is decided: on the host (or alone, offline). A machine that fires
# says from where and which way; the host traces the shot through the world as the shooter saw it
# (Physics.rewind to the shooter's view time), against the walls and the hit boxes of everyone
# else, and hurts whoever it met by the part of the body it met. Every machine then hears of the
# hit, or of the mark on the wall, to show it.
#
#   Combat.fire(shooter_key, eye.position, eye.forward)
#   Combat.on_hit { |hit| ... }   # hit[:shooter], hit[:target], hit[:region] (a text), hit[:damage], hit[:point]
#
# A fighter (a player or the bot) is known by its key ("hero-<id>" or "bot"): see Combat.join.
module Combat
  RANGE = 120.0               # meters a shot reaches
  SHOT = :shot                # a guest's word to the host that it fired
  HIT = :hit                  # the host's word that a shot hurt someone
  IMPACT = :impact            # ... or met a wall
  # Damage by the part of the body a shot met; a region not named takes the body's.
  DAMAGE = { head: 100, chest: 34, belly: 28, arm: 18, leg: 20 }.freeze
  BODY_DAMAGE = 25
  WORLD_LAYERS = %i[default hitbox].freeze
  HERO_PREFIX = "hero-".freeze  # a player's key, followed by its machine's id
  BOT_KEY = "bot".freeze
  HOLE_SIZE = 0.12            # meters across a bullet hole
  HOLE_ALPHA = 220
  DUST_COUNT = 8
  DUST_SPEED = 2.0            # meters a second the dust of an impact flies at
  MOST_ORIGIN_DRIFT = 3.0     # meters from its body a guest's shot may start (its lag, running)

  class << self
    # Starts listening for shots and their outcome (from the game's first object, once a level).
    def start
      @fighters = {}
      @hit_listeners = []
      Network.on(SHOT) { |shot, from, view_time| judge_guest_shot(shot, from, view_time) }
      Network.on(HIT) { |hit, _from, _time| heard_hit(hit) }
      Network.on(IMPACT) { |impact, _from, _time| heard_impact(impact) }
    end

    # A fighter takes part: its key, its body (where its hit boxes hang) and its Health.
    def join(key, body, health) = (@fighters ||= {})[key] = { body: body, health: health }

    def leave(key) = (@fighters || {}).delete(key)

    def fighter(key) = (@fighters || {})[key]

    def fighter_keys = (@fighters || {}).keys

    # What a ray from that fighter passes through: its own hit boxes, and the fallen's.
    def see_through(key)
      passed = (@fighters || {}).select { |other, _fighter| see_through?(other, key) }
      passed.values.flat_map { |fighter| Soldier.hitboxes_of(fighter[:body]) }
    end

    # |hit| for each shot that hurt someone, on every machine.
    def on_hit(&block) = (@hit_listeners ||= []) << block

    # Whether this machine decides the shots.
    def judge? = !Network.online? || Network.host?

    # This machine's fighter fired: judged here, or sent to the host.
    def fire(key, origin, direction)
      shot = { key: key, from: origin, aim: direction }
      return judge(shot, nil) if judge?

      Network.emit(SHOT, shot, to: :host)
    end

    # The damage a shot does to that part of the body.
    def damage_for(region) = DAMAGE.fetch(region&.to_sym, BODY_DAMAGE)

    # On the host: traces a shot as its shooter saw it, and tells everyone what it met.
    def judge(shot, view_time)
      shooter = fighter(shot[:key])
      return if shooter.nil? || shooter[:health].dead?

      hit = Physics.rewind(view_time) { trace(shot) }
      hit && hurt(shot, hit) || mark(shot, hit)
    end

    private

    def see_through?(other, key) = other == key || fighter(other)[:health].dead?

    # (A guest speaks for its own hero only, from where its hero stands.)
    def judge_guest_shot(shot, from, view_time)
      judge(shot, view_time) if fair_shot?(shot, from)
    end

    def fair_shot?(shot, from)
      shooter = shot.is_a?(Hash) && shot[:key] == "#{HERO_PREFIX}#{from}" && fighter(shot[:key])
      shooter && well_formed?(shot) && near_body?(shot[:from], shooter)
    end

    def well_formed?(shot) = shot[:from].is_a?(Vector3) && shot[:aim].is_a?(Vector3)

    def near_body?(point, shooter) = (point - shooter[:body].transform.position).length <= MOST_ORIGIN_DRIFT

    # (The fighters' capsules are on a layer shots pass through: they meet the hit boxes inside.)
    def trace(shot)
      Physics.raycast(shot[:from], shot[:aim].normalized, RANGE, layers: WORLD_LAYERS, ignore: see_through(shot[:key]))
    end

    # The fighter a hit box hangs from, and the damage; false when the hit was no hit box.
    def hurt(shot, hit)
      target_key = owner_of(hit[:object])
      return false if target_key.nil? || target_key == shot[:key]

      region = Hitboxes.region(hit)
      tell(HIT, { shooter: shot[:key], from: shot[:from], target: target_key, region: region.to_s,
                  damage: damage_for(region), point: hit[:point], normal: hit[:normal] })
    end

    def owner_of(object)
      @fighters.each { |key, fighter| return key if Soldier.hangs_from?(object, fighter[:body]) }
      nil
    end

    # A shot into a wall leaves a mark; one into the sky only a sound.
    def mark(shot, hit)
      tell(IMPACT, { shooter: shot[:key], from: shot[:from], point: hit&.[](:point), normal: hit&.[](:normal) })
      nil
    end

    # Heard here, and by every other machine.
    def tell(name, data)
      Network.emit(name, data) if Network.online?
      name == HIT ? heard_hit(data) : heard_impact(data)
      true
    end

    def heard_hit(hit)
      wound(hit) if judge?
      heard_shot(hit)
      Audio.play(:hit) if hit[:target] == Arena.my_key
      (@hit_listeners || []).each { |listener| listener.call(hit) }
    end

    def wound(hit) = fighter(hit[:target])&.[](:health)&.take(hit[:damage], attacker: hit[:shooter])

    def heard_impact(impact)
      heard_shot(impact)
      return if impact[:point].nil?

      Decals.place(impact[:point], impact[:normal], size: HOLE_SIZE, color: :black, alpha: HOLE_ALPHA)
      Particles.burst(impact[:point], count: DUST_COUNT, color: :gray, speed: DUST_SPEED)
    end

    # The shooter's body shows the shot, and everyone but the shooter hears it from where it was.
    def heard_shot(said)
      body = fighter(said[:shooter])&.[](:body)
      Soldier.body_of(body)&.fired if body
      Audio.play_at(:shot, said[:from]) unless said[:shooter] == Arena.my_key
    end
  end
end
