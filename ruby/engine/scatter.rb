# Copies of an object's mesh in great numbers that are not objects of their own: a meadow's grass,
# a forest's trees, the rubble of a ruined city. They are only drawn (nothing collides with them or
# runs on them), so a scene can have tens of thousands; and they are drawn a few at a time, by
# patches of ground, which is far cheaper than as many objects. The template is usually a prefab,
# hidden in the game; the copies take its mesh (not its children's), tint and drawing distances
# as they are when placed. Where they go depends only on the seed: every machine of a game, the
# dedicated server's included, places the same copies.
#
#   meadow = Scatter.place("GrassTuft", count: 50_000, area: [Vector3[-80, 0, -80], Vector3[80, 0, 80]],
#                          ground: Scene.find("Ground"), seed: 7, scale: 0.7..1.4, align: true)
#   meadow.count    # how many found ground to stand on
#   meadow.remove
class Scatter
  LEAST_OF_LAYER = 0.5 # the share of a spot layer: needs when least: is not given
  IMPOSTOR_ATLAS = 2048 # pixels across an impostor's pictures when impostor_atlas: is not given

  attr_reader :count

  # area: two opposite corners of a box. ground: an object with a collider: each copy stands where a
  # ray straight down meets it first, and a try that meets something else first, or nothing,
  # places none (the corners' heights then hardly matter); without it, copies stand on the box's
  # bottom. scale: a number, or a range each copy is scaled within (on top of the template's own
  # scale). align: true leans them with the slope they stand on (grass); false keeps them upright
  # (trees, buildings). layer: the name of one of the ground's layers (a ground with ground layers,
  # experimental as they are): copies grow only where its painted weight is at least `least` (0 to
  # 1), as grass on the grass and not on the road. How they look:
  #   tints: [[r, g, b], ...]  each copy takes a color at random along the list (up to 16)
  #   tint_variation: 0.1      each copy brighter or darker by up to this share
  #   fade: 4.0                meters over which copies fade out before the template's visible_to
  #                            (and in after its visible_from) instead of popping
  #   lods: [["TreeMid", 40.0]] lighter mesh starts taking over at 40 meters, over fade meters
  #   normals_up: 0.8          0..1: grass cards lit as the ground they stand on, not as flat cards
  #   cover_from: 30.0         with layer: copies end 30 meters away (fading over fade meters) and
  #                            past there the layer takes their color: a far meadow that is still
  #                            green, at no cost of copies
  #   impostor_from: 150.0     past 150 meters each copy is a quad showing pictures of the mesh
  #                            taken from all around (baked once as the scene loads), lit and
  #                            shadowed: a far forest at two triangles a tree. It cross-fades with
  #                            the last level over fade meters
  #   impostor_atlas: 2048     pixels across those pictures (256 to 4096, a power of two)
  #   impostor_views: 12       pictures along each side of their grid (4 to 32, each at least
  #                            32 pixels across): more turn more smoothly as the eye goes round.
  #                            Without it, 12, or as many as a smaller atlas holds
  # How the copies share the ground:
  #   spacing: 4.0             no two copies stand closer than 4 meters on the ground's plane (trunks
  #                            and crowns that do not run into each other); count: stays the number
  #                            of tries, so a crowded area places fewer
  #   apart_from: [oaks, firs] keeps that spacing from those sets' copies too: species placed one
  #                            call each share one spacing (needs spacing:)
  #   clumps: {size: 12, share: 0.4} copies gather in patches about 12 meters across that cover
  #                            about 0.4 of the area (above 0, up to 1), thinning out at their edges
  def self.place(template, count:, area:, ground: nil, seed: 0, scale: 1.0, align: false, layer: nil, least: nil,
                 spacing: nil, apart_from: nil, clumps: nil, **looks)
    low, high = area
    smallest, largest = scale.is_a?(Range) ? [scale.begin, scale.end] : [scale, scale]
    raise ArgumentError, "Scatter.place: cover_from: needs a layer:" if cover_without_layer?(layer, looks)

    id, placed = __place(template, count, low, high, ground, seed, smallest.to_f, largest.to_f, align, layer,
                         layer_share(layer, least), spread(spacing, apart_from, clumps), *look_options(**looks))
    new(id, placed)
  end

  # spacing:, apart_from:, clumps: as Scatter.__place takes them: [meters or nil, the sets' ids, the
  # clumps' size and share or nil].
  def self.spread(spacing, apart_from, clumps)
    raise ArgumentError, "Scatter.place: apart_from: needs a spacing:" if apart_without_spacing?(spacing, apart_from)

    [spacing&.to_f, ids_of(apart_from), *clump_numbers(clumps)]
  end

  def self.apart_without_spacing?(spacing, apart_from) = spacing.nil? && !(apart_from.nil? || apart_from == [])

  # The ids of the sets apart_from: names.
  def self.ids_of(sets)
    return [] if sets.nil?
    raise ArgumentError, "Scatter.place: apart_from: must be a list of Scatter sets" unless list_of_sets?(sets)

    sets.map(&:__id)
  end

  def self.list_of_sets?(sets) = sets.is_a?(Array) && sets.all?(Scatter)

  # clumps: {size:, share:} as two numbers, or two nils without it.
  def self.clump_numbers(clumps)
    return [nil, nil] if clumps.nil?
    raise ArgumentError, "Scatter.place: clumps: needs size: and share:" unless clump_hash?(clumps)

    [clumps[:size].to_f, clumps[:share].to_f]
  end

  def self.clump_hash?(clumps) = clumps.is_a?(Hash) && clumps.key?(:size) && clumps.key?(:share)

  # least: for layer:, which it means nothing without.
  def self.layer_share(layer, least)
    raise ArgumentError, "Scatter.place: least: needs a layer:" if least_without_layer?(layer, least)

    least.nil? ? LEAST_OF_LAYER : least
  end

  def self.least_without_layer?(layer, least) = layer.nil? && !least.nil?
  def self.cover_without_layer?(layer, looks) = layer.nil? && !looks[:cover_from].nil?

  # The look options in the order Scatter.__place takes them.
  def self.look_options(tints: nil, tint_variation: 0.0, fade: 0.0, normals_up: 0.0, lods: nil, cover_from: nil,
                        impostor_from: nil, impostor_atlas: IMPOSTOR_ATLAS, impostor_views: nil)
    [tints, tint_variation.to_f, fade.to_f, normals_up.to_f, lods, cover_from&.to_f, impostor_from&.to_f,
     Integer(impostor_atlas), impostor_views && Integer(impostor_views)]
  end

  def initialize(id, count)
    @id = id
    @count = count
  end

  # Takes the copies away: true the first time.
  def remove = Scatter.__remove(@id)

  # What Scatter.place's apart_from: tells the engine a set by.
  def __id = @id
end
