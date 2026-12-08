# Rivers: water that runs along a path. Give the middle of the water's surface, upstream first, and
# the river follows it: downhill where the points go down (a sudden drop between two points is a
# short cascade), faster and whiter where it is steep, fast or narrow, with foam along its banks and
# round the rocks in it. Its ripples and foam run with the flow. It is water like a lake's:
# refraction, reflections, Water.height_at, buoyancy (on its slope too). Experimental.
#
#   river = River.new(points: [Vector3[0, 12, 0], Vector3[2, 11, 20], Vector3[6, 7, 34], Vector3[6, 6.5, 60]],
#                     width: [4.0, 4.0, 2.5, 5.0], speed: 1.2, sound: :river)
#   river.object   # the GameObject showing it
#   river.remove
#
# width: meters, one for all or one for each point. speed: m/s where it is level and of its usual
# width. foam: 0 to 1, white water everywhere besides what slopes and banks add. color: its deep
# color (a name, [r, g, b]); absorption: [r, g, b] per meter (more: murkier); ripple: and
# ripple_length: meters. sound: a looping sound of the game's sounds/ folder played along the river
# (one every SOUND_SPACING meters, at most MOST_SOUNDS), at volume:.
class River
  SPEED = 1.0
  FOAM = 0.0
  COLOR = [36, 66, 60].freeze             # its deep color, as a picker shows it
  ABSORPTION = [0.45, 0.11, 0.09].freeze  # per meter: clear, a little green
  RIPPLE = 0.03                           # meters high
  RIPPLE_LENGTH = 0.6                     # meters long
  VOLUME = 1.0
  SOUND_SPACING = 15.0  # meters between the sounds along a river
  MOST_SOUNDS = 8
  SOUND_NEAR = 4.0      # meters within which a sound is at its full volume
  SOUND_FAR = 60.0      # and beyond which it is not heard

  attr_reader :object

  def initialize(points:, width:, speed: SPEED, foam: FOAM, sound: nil, volume: VOLUME, name: "River", **look)
    points = River.vectors(points)
    widths = width.is_a?(Array) ? width.map(&:to_f) : width.to_f
    @object = River.__make(name.to_s, points, widths, speed.to_f, foam.to_f, River.look(**look))
    @sounds = sound ? River.sounds(River.spaced(points), sound, volume) : []
  end

  # Takes the river away, and its sounds: true the first time.
  def remove
    @sounds.each { |id| Audio.stop(id) }
    @sounds = []
    return false unless @object&.alive?

    @object.destroy
    true
  end

  # The look River.__make and Waterfall.__make take: [r, g, b, absorption r, g, b, ripple, ripple_length].
  def self.look(color: COLOR, absorption: ABSORPTION, ripple: RIPPLE, ripple_length: RIPPLE_LENGTH)
    raise ArgumentError, "absorption: is [red, green, blue] per meter" unless absorption.size == 3

    [*UI.rgb(color).first(3).map(&:to_f), *absorption.map(&:to_f), ripple.to_f, ripple_length.to_f]
  end

  def self.vectors(points)
    raise ArgumentError, "points: is a list of Vector3 or [x, y, z]" unless points.is_a?(Array)

    points.map { |point| point.is_a?(Vector3) ? point : Vector3[*point] }
  end

  # Points of the path about SOUND_SPACING meters apart, its first one included.
  def self.spaced(points)
    kept = [points.first]
    points.each { |point| kept << point if kept.last.distance_to(point) >= SOUND_SPACING }
    kept.first(MOST_SOUNDS)
  end

  # A looping sound at each place; the ids of the ones that play.
  def self.sounds(places, sound, volume)
    places.filter_map do |place|
      Audio.play_at(sound, place, loop: true, volume: volume.to_f, reference_distance: SOUND_NEAR,
                                  max_distance: SOUND_FAR)
    end
  end
end
