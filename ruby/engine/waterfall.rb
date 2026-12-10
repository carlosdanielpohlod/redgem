# Waterfalls: a sheet of water falling from a lip, clear at the lip and white lower down, in ropes,
# breaking into clumps and drops at its sides and near its foot, with a foam pool where it lands
# (on a River or a lake), mist and spray rising there, drops off the lip's sides, and its roar. Give
# the lip and the foot (the sheet arcs out from the lip as thrown water does), or more points for the
# curve it falls along, or the lip and the foot with a profile: the sheet hugs a stepped rock face.
# Experimental.
#
#   fall = Waterfall.new(points: [Vector3[6, 7, 34], Vector3[6, 2, 36]], width: 3.0, sound: :waterfall)
#   Waterfall.new(points: [Vector3[0, 9, 0], Vector3[0, 0, 2.2]], width: 3.0,
#                 profile: [[0.3, 0.2], [2.9, 0.2, 3.2], [2.9, 1.2], [5.9, 1.2, 2.6], [5.9, 2.2]])
#   fall.object   # the GameObject showing it
#   fall.remove
#
# width: meters at the lip (it spreads a little as it falls). speed: m/s it leaves the lip at.
# pool: the foam pool's radius in meters (the sheet's width unless given; 0 for none). basin: the
# radius in meters of a round plunge basin of calm water around the foot (none unless given), its rim
# a little irregular; cheaper than still water from the scene file. Landing in a River made before
# it, the basin takes that river's look and lies just under its surface, so the two meet with no
# seam. mist: false leaves out the mist, spray and drops; mist_opacity: how opaque the fine mist
# rising from the foot is, from 0 (none) to 1
# (as usual). density: how solid the sheet stays down to its foot, from 0 (broken into clumps
# and drops) to 1 (whole). aeration: how soon it takes in air and turns white, from 0 (clear all the
# way down) to 4 (1 as usual: white from about halfway down a fall of a few meters). wet: how many
# meters round the fall its spray wets the rock and ground, darker and glossy (0 dry, up to 10).
# rope_spacing: meters from one rope of water to the next across the sheet (0.42 as usual, 0.1 to 2).
# rope_length: meters each rope runs down it before it thins and breaks off (6.25 as usual, 0.5 to
# 30): shorter than the drop, they break off and start again on the way down. rope_irregularity: from
# 0 (each rope like the next) to 1 (each wider or narrower, nearer or farther from the next, and
# broken off and started again at heights of its own). nil for any of them: as usual.
# profile: steps the sheet's middle passes through from its lip to its foot, each [down, out] or
# [down, out, width]: meters under the lip, meters out from it (the way the water leaves it, toward
# the foot), and its width there (it spreads by itself where none is given). The sheet runs straight
# from one to the next, its bends rounded only a little, so it hugs a stepped rock face; each step
# no higher than the one before. Only with points: of the lip and the foot.
# color:, absorption:, ripple:, ripple_length: as River.new's.
# sound: a looping sound of the game's sounds/ folder played at its foot, at volume:.
class Waterfall
  SPEED = 1.5
  DENSITY = 0.8
  AERATION = 1.0
  MIST_OPACITY = 1.0
  NO_MIST = 0.0
  WET = 1.5
  ROPE_SPACING = 0.42
  ROPE_LENGTH = 6.25
  ROPE_IRREGULARITY = 0.0
  NO_WIDTH = 0.0  # a profile's step with no width of its own
  SOUND_NEAR = 6.0   # meters within which its sound is at full volume
  SOUND_FAR = 90.0   # and beyond which it is not heard
  # Where the water lands, at a few places across its foot (shares of its width from the middle):
  # droplets thrown high and low splashes churning the pool. The fine mist drifting up from its
  # middle is the engine's (scene/fall_mist.hpp).
  IMPACT = [-0.35, 0.0, 0.35].freeze
  # Droplets send the sun's light on forward (Particles' scatter:): they glow seen against it.
  DROPLET_SCATTER = 0.5
  SPRAY = { rate: 16.0, color: :white, alpha: [220, 140, 0], speed: 4.0, spread: 40.0, life: 0.8,
            size: [0.03, 0.08], gravity: 1.0, lit: true, scatter: DROPLET_SCATTER }.freeze
  CHURN = { rate: 20.0, color: :white, alpha: [180, 90, 0], speed: 1.6, spread: 80.0, life: 0.6,
            size: [0.08, 0.18], gravity: 1.0, lit: true, scatter: DROPLET_SCATTER }.freeze
  HALF = 0.5
  TWICE = 2.0
  # Drops torn off the sheet's sides as it leaves the lip.
  DROPS = { rate: 30.0, color: :white, alpha: [200, 140, 0], speed: 1.2, spread: 25.0, life: 1.4,
            size: [0.025, 0.05], gravity: 1.0, lit: true, scatter: DROPLET_SCATTER }.freeze

  attr_reader :object

  def initialize(points:, width:, speed: SPEED, pool: nil, basin: nil, density: DENSITY, aeration: AERATION,
                 wet: WET, rope_spacing: ROPE_SPACING, rope_length: ROPE_LENGTH,
                 rope_irregularity: ROPE_IRREGULARITY, mist: true, mist_opacity: MIST_OPACITY, sound: nil,
                 volume: River::VOLUME, profile: nil, name: "Waterfall", **look)
    opacity = Waterfall.mist_opacity(mist_opacity)
    points = River.vectors(points)
    ropes = Waterfall.ropes(rope_spacing, rope_length, rope_irregularity)
    shape = [Waterfall.body(density, aeration, wet), ropes, Waterfall.profile(profile)]
    @object = Waterfall.__make(name.to_s, points, width.to_f, speed.to_f, (pool || width).to_f, basin.to_f, *shape,
                               *Waterfall.looks(points.last, basin.to_f, River.look(**look)))
    @emitters = mist ? Waterfall.emitters(@object, points, width, opacity) : []
    @sounds = sound ? River.sounds([points.last], sound, volume) : []
  end

  # The fall's look `own` and its basin's round a foot at `foot`, `radius` meters across: the river's
  # it lands in, else the fall's own.
  def self.looks(foot, radius, own)
    river = radius.positive? ? River.under(foot, radius) : nil
    [own, river ? river.look : own]
  end

  # What the engine makes its sheet of: [density, aeration, wet], each its default when nil.
  def self.body(density, aeration, wet)
    [(density || DENSITY).to_f, (aeration || AERATION).to_f, (wet || WET).to_f]
  end

  # What the engine makes its ropes of: [spacing, length, irregularity], each its default when nil. What
  # is not a number is left for the engine to refuse.
  def self.ropes(spacing, length, irregularity)
    given = [spacing, length, irregularity].zip([ROPE_SPACING, ROPE_LENGTH, ROPE_IRREGULARITY])
    given.map { |value, usual| engine_number(value.nil? ? usual : value) }
  end

  # A number as the engine takes it (a Float); what is not a number is left for the engine to refuse.
  def self.engine_number(value)
    value.is_a?(Numeric) ? value.to_f : value
  end

  # A profile as the engine takes it: each step [down, out, width] (width 0: as it spreads by itself);
  # none when nil. A step that is not a list of two or three numbers is left for the engine to refuse.
  def self.profile(steps)
    return [] unless steps
    raise ArgumentError, "profile: is a list of [down, out] or [down, out, width] steps" unless steps.is_a?(Array)

    steps.map { |step| without_width?(step) ? [*step, NO_WIDTH] : step }
  end

  # Whether a profile's step is only [down, out].
  def self.without_width?(step)
    step.is_a?(Array) && step.size == 2
  end

  # `mist_opacity:` as a Float, refused unless a number from none to as usual.
  def self.mist_opacity(value)
    raise ArgumentError, "mist_opacity: must be a number from 0 to 1" unless opacity?(value)

    value.to_f
  end

  def self.opacity?(value)
    value.is_a?(Numeric) && value >= NO_MIST && value <= MIST_OPACITY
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

  # Mist (`opacity` as opaque as usual), spray and splashes across the foot, drops off the lip's sides.
  def self.emitters(object, points, width, opacity)
    impact(object, points, width, opacity) + drops(object, points, width)
  end

  # The mist at the middle of the foot (none when `opacity` is 0), spray and churn across it, offset
  # from the object (at the lip).
  def self.impact(object, points, width, opacity)
    foot = points.last - points.first
    side = side_of(points, width)
    splashes = IMPACT.flat_map { |share| splash(object, foot + (side * (share * TWICE))) }
    mist = opacity.positive? ? [Particles::Emitter.new(__mist(object, foot, opacity))] : []
    mist + splashes
  end

  # The spray and churn at one place, `offset` from the object.
  def self.splash(object, offset)
    [SPRAY, CHURN].map { |settings| Particles.emitter(object, offset: offset, **settings) }
  end

  # The drop emitters at both sides of the lip, throwing drops the way the water goes over it.
  def self.drops(object, points, width)
    away = away_from_lip(points)
    side = side_of(points, width)
    [side, side * -1].map { |offset| Particles.emitter(object, offset: offset, direction: away, **DROPS) }
  end

  # Half the width across the way the water leaves the lip, level.
  def self.side_of(points, width)
    away = away_from_lip(points)
    Vector3[-away.z, 0, away.x] * (width.to_f * HALF)
  end

  # The level way the water leaves the lip: toward the first point not straight under it.
  def self.away_from_lip(points)
    lip = points.first
    level = points.drop(1).map { |point| Vector3[point.x - lip.x, 0, point.z - lip.z] }
    level.find { |run| run.length > Float::EPSILON }.normalized
  end
end
