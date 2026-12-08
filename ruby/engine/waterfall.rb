# Waterfalls: a sheet of water falling from a lip, clear at the lip and white lower down, in ropes,
# breaking into clumps and drops at its sides and near its foot, with a foam pool where it lands
# (on a River or a lake), mist and spray rising there, drops off the lip's sides, and its roar. Give
# the lip and the foot (the sheet arcs out from the lip as thrown water does), or more points for the
# curve it falls along. Experimental.
#
#   fall = Waterfall.new(points: [Vector3[6, 7, 34], Vector3[6, 2, 36]], width: 3.0, sound: :waterfall)
#   fall.object   # the GameObject showing it
#   fall.remove
#
# width: meters at the lip (it spreads a little as it falls). speed: m/s it leaves the lip at.
# pool: the foam pool's radius in meters (the sheet's width unless given; 0 for none). basin: the
# radius in meters of a round plunge basin of calm water around the foot (none unless given), its rim
# a little irregular; cheaper than still water from the scene file. mist: false leaves out the mist,
# spray and drops. color:, absorption:, ripple:, ripple_length: as River.new's.
# sound: a looping sound of the game's sounds/ folder played at its foot, at volume:.
class Waterfall
  SPEED = 1.5
  SOUND_NEAR = 6.0   # meters within which its sound is at full volume
  SOUND_FAR = 90.0   # and beyond which it is not heard
  # Fine mist drifting up from the foot, and droplets thrown out of the pool.
  MIST = { rate: 14.0, color: :white, alpha: [0, 70, 40, 0], speed: 0.8, spread: 70.0, life: 3.5,
           size: [0.6, 2.0, 3.2], gravity: -0.03, lit: true, soft: 0.6 }.freeze
  SPRAY = { rate: 45.0, color: :white, alpha: [210, 120, 0], speed: 3.5, spread: 55.0, life: 0.9,
            size: [0.04, 0.09], gravity: 1.0, lit: true }.freeze
  HALF = 0.5
  # Drops torn off the sheet's sides as it leaves the lip.
  DROPS = { rate: 30.0, color: :white, alpha: [200, 140, 0], speed: 1.2, spread: 25.0, life: 1.4,
            size: [0.025, 0.05], gravity: 1.0, lit: true }.freeze

  attr_reader :object

  def initialize(points:, width:, speed: SPEED, pool: nil, basin: nil, mist: true, sound: nil,
                 volume: River::VOLUME, name: "Waterfall", **look)
    points = River.vectors(points)
    pool = (pool || width).to_f
    @object = Waterfall.__make(name.to_s, points, width.to_f, speed.to_f, pool, basin.to_f, River.look(**look))
    @emitters = mist ? Waterfall.emitters(@object, points, width) : []
    @sounds = sound ? River.sounds([points.last], sound, volume) : []
  end

  # Takes the waterfall away, its mist and its sound: true the first time.
  def remove
    @sounds.each { |id| Audio.stop(id) }
    @sounds = []
    return false unless @object&.alive?

    @emitters.each(&:stop)
    @object.destroy
    true
  end

  # Mist and spray at the foot, drops off the lip's sides.
  def self.emitters(object, points, width)
    mist(object, points.last - points.first) + drops(object, points, width)
  end

  # The mist and spray emitters at the foot, `offset` from the object (at the lip).
  def self.mist(object, offset)
    [MIST, SPRAY].map { |settings| Particles.emitter(object, offset: offset, **settings) }
  end

  # The drop emitters at both sides of the lip, throwing drops the way the water goes over it.
  def self.drops(object, points, width)
    away = away_from_lip(points)
    side = Vector3[-away.z, 0, away.x] * (width.to_f * HALF)
    [side, side * -1].map { |offset| Particles.emitter(object, offset: offset, direction: away, **DROPS) }
  end

  # The level way the water leaves the lip: toward the first point not straight under it.
  def self.away_from_lip(points)
    lip = points.first
    level = points.drop(1).map { |point| Vector3[point.x - lip.x, 0, point.z - lip.z] }
    level.find { |run| run.length > Float::EPSILON }.normalized
  end
end
