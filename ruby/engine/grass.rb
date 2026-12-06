# Grass blades the graphics card grows: a field of them over the ground, each blade a few triangles
# the vertex shader shapes from the field's look and a hash of where it stands, coloured by one of
# the blades of the template's own picture. Far cheaper than scanned clumps, with the same picture.
# The field is laid as patches of blades, one to each cell of a grid about `spacing` meters a side,
# each standing on the ground and leaning with its slope; lighter levels farther off draw fewer,
# wider blades, so the field thins little as it recedes. The template is a hidden object whose mesh's
# material the blades are drawn with (a grass card's or scan's); its tint and drawing distances
# hold. Experimental: the look's numbers may still change.
#
#   field = Grass.field("TuftTemplate", area: [Vector3[-40, 0, -40], Vector3[40, 0, 40]],
#                       ground: Scene.find("Ground"), layer: "grass", spacing: 0.9,
#                       blades: 60, length: 0.3..0.8, width: 0.02, curl: 2.0,
#                       lods: [[0.5, 2, 18.0], [0.25, 1, 40.0]], fade: 6.0, cover_from: 55.0)
#   field.count    # how many cells found ground to stand on
#   field.remove
class Grass
  LEAST_OF_LAYER = 0.5 # the share of a spot layer: needs when least: is not given
  # A blade's look when not given: how many a patch has, their segments (two triangles each, the
  # last one), how far from a patch's middle they stand (meters), how long and wide (at the root),
  # how far they lean at the root and curl more by the tip (radians), and their roots' shade.
  LOOK = { blades: 60, segments: 5, radius: 0.35, length: 0.3..0.8, width: 0.012, tilt: 0.45, curl: 1.9,
           root_shade: 0.3 }.freeze

  attr_reader :count

  # area, ground, layer, least, seed, scale, tints, tint_variation, fade, normals_up, cover_from: as
  # Scatter.place's (the patches always lean with the ground). spacing: meters between patches.
  # lods: [[share of the blades, segments, meters], ...] up to three lighter levels, each taking over
  # from its distance (over fade meters), its blades wider by as much as there are fewer.
  # The look (see LOOK): blades:, segments:, radius:, length: (a range or a number), width:, tilt:,
  # curl:, root_shade:.
  def self.field(template, area:, ground:, spacing: 1.0, seed: 0, scale: 1.0, layer: nil, least: nil, lods: nil,
                 **options)
    low, high = area
    smallest, largest = scale.is_a?(Range) ? [scale.begin, scale.end] : [scale, scale]
    look, looks = split_options(options)
    tints, variation, fade, normals_up, _, cover_from = Scatter.look_options(**looks)
    id, placed = __field(template, low, high, ground, spacing.to_f, seed.to_f, smallest.to_f, largest.to_f, layer,
                         layer_share(layer, least), look_numbers(**look), lods, tints, variation, fade, normals_up,
                         cover_from)
    new(id, placed)
  end

  # The options naming the blades' look, and the rest (how the patches look, as Scatter's).
  def self.split_options(options)
    look = options.slice(*LOOK.keys)
    [LOOK.merge(look), options.reject { |key, _| LOOK.key?(key) }]
  end

  def self.layer_share(layer, least)
    raise ArgumentError, "Grass.field: least: needs a layer:" if layer.nil? && !least.nil?

    least.nil? ? LEAST_OF_LAYER : least.to_f
  end

  # The look in the order Grass.__field takes it.
  def self.look_numbers(blades:, segments:, radius:, length:, width:, tilt:, curl:, root_shade:)
    shortest, longest = length.is_a?(Range) ? [length.begin, length.end] : [length, length]
    [blades, segments, radius, shortest, longest, width, tilt, curl, root_shade].map(&:to_f)
  end

  def initialize(id, count)
    @id = id
    @count = count
  end

  # Takes the blades away: true the first time.
  def remove = Scatter.__remove(@id)
end
