# What a shot looks like where it lands and where it leaves: a hole, hot sparks, chips and a puff
# of dust off the wall, and a flash with a wisp of smoke at the muzzle. Looks only: nothing collides
# with them.
#
#   Impacts.land(point, normal)       # a shot met a wall
#   Impacts.flash(muzzle, aim)        # a shot left a gun
module Impacts
  HOLE_SIZE = 0.12            # meters across a bullet hole
  HOLE_ALPHA = 220
  SPARKS = { count: 10, color: [[255, 236, 190], [255, 150, 60], [120, 40, 10]], size: [0.045, 0.015],
             speed: 7.0, spread: 55.0, life: 0.22, gravity: 1.0, glow: true }.freeze
  CHIPS = { count: 6, color: [70, 66, 60], size: 0.022, speed: 3.2, spread: 50.0, life: 0.7, gravity: 1.0,
            lit: true }.freeze
  DUST = { count: 5, color: [168, 160, 146], size: [0.08, 0.35, 0.6], alpha: [0, 120, 70, 0], speed: 0.9,
           spread: 35.0, life: 1.1, gravity: -0.04, lit: true, soft: 0.25 }.freeze
  FLASH = { count: 3, color: [[255, 250, 230], [255, 180, 80]], size: [0.04, 0.012], speed: 0.8, spread: 18.0,
            life: 0.05, gravity: 0.0, glow: true }.freeze
  SMOKE = { count: 2, color: [190, 188, 182], size: [0.04, 0.22], alpha: [0, 60, 0], speed: 0.6, spread: 25.0,
            life: 0.6, gravity: -0.1, lit: true, soft: 0.1 }.freeze

  class << self
    def land(point, normal)
      Decals.place(point, normal, size: HOLE_SIZE, color: :black, alpha: HOLE_ALPHA)
      [SPARKS, CHIPS, DUST].each { |look| Particles.burst(point, direction: normal, **look) }
    end

    def flash(muzzle, aim)
      [FLASH, SMOKE].each { |look| Particles.burst(muzzle, direction: aim, **look) }
    end
  end
end
