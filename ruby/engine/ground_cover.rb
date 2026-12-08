# Ground cover: dense, low plants and litter over a forest's floor (fallen leaves, clover, moss,
# small ferns, seedlings), so no flat ground picture shows between the plants at eye level. It is a
# Grass.field whose blades are cards: each shows one cell of its template's picture, an atlas of
# `atlas: [columns, rows]` cells, each a cut-out plant or leaf standing on the cell's bottom edge.
# The graphics card shapes every card from a hash of where its patch stands, so a field costs a
# few triangles a card and no memory a card; lighter levels farther off draw fewer, bigger cards,
# and the field thins out to its ground layer's color where it ends (cover_from:). The template is
# a hidden object whose mesh's material (a cut-out, two-sided) holds the atlas. Each cell may be
# shown more often than others (weights:) and lean its own way (lies:: litter lying flat, sprouts
# standing in the same field), and standing cards may stand crossed in pairs (crossed: true), so
# that one seen edge on still shows the other. Experimental.
#
#   litter = GroundCover.field("LitterAtlas", area: [Vector3[-40, 0, -40], Vector3[40, 0, 40]],
#                              ground: Scene.find("Ground"), layer: "forest", spacing: 0.5,
#                              cards: 24, atlas: [2, 2], size: 0.12..0.3, lie: 1.1..1.5, curl: -0.4,
#                              lods: [[0.5, 1, 8.0], [0.25, 1, 18.0]], fade: 4.0, cover_from: 30.0)
#   floor = GroundCover.field("FloorAtlas", area: [Vector3[-40, 0, -40], Vector3[40, 0, 40]],
#                             ground: Scene.find("Ground"), atlas: [2, 2], weights: [4, 4, 1, 1],
#                             lies: [1.3..1.5, 1.3..1.5, 0.1..0.4, 0.1..0.4], crossed: true)
#   litter.count    # how many patches found ground to stand on
#   litter.remove
class GroundCover
  # The cards' look when not given: how many a patch has and their segments (two triangles each),
  # how far from a patch's middle they stand (meters), the atlas's columns and rows, how long a card
  # is (meters) and how wide for its length, how far it leans from upright (radians: from the
  # first to the last; half a pi lies flat), how much more it curls by its tip (below zero: up), and
  # its root's shade, brightness spread, share dry and dry tint. Then how often each cell shows
  # (weights:, one number a cell, row by row; nil: all alike), how each leans (lies:, a range or a
  # number a cell; nil: all within lie:), and whether standing cards stand crossed in pairs (each
  # pair two of cards:; a lying card's partner is left out).
  LOOK = { cards: 16, segments: 2, radius: 0.4, atlas: [1, 1], size: 0.15..0.3, aspect: 1.0, lie: 0.3..1.2,
           curl: 0.4, root_shade: 0.6, brightness: 0.2, dry: 0.0, dry_tint: [1.0, 0.8, 0.55], weights: nil,
           lies: nil, crossed: false }.freeze
  OWN = %i[blades length tilt width].freeze # Grass.field's look that cards:, size:, lie: and aspect: set

  # area, ground, spacing, seed, scale, layer, least, lods, tints, tint_variation, fade, normals_up,
  # cover_from: as Grass.field's (lods: [[share of the cards, segments, meters], ...]). The look:
  # see LOOK (size: and lie: a range or a number).
  def self.field(template, area:, ground:, spacing: 0.5, **options)
    raise ArgumentError, "GroundCover.field: cards:, size:, lie: and aspect: set #{OWN.join(", ")}" if own?(options)

    look, rest = split_options(options)
    new(Grass.field(template, area: area, ground: ground, spacing: spacing, **blade_look(**look), **rest))
  end

  def self.own?(options) = OWN.any? { |key| options.key?(key) }

  # The options naming the cards' look (with LOOK's for those not given), and the rest.
  def self.split_options(options)
    [LOOK.merge(options.slice(*LOOK.keys)), options.reject { |key, _| LOOK.key?(key) }]
  end

  # The look as Grass.field takes it: cards as its blades, their size as its length, the most they
  # lean as its tilt, and the atlas with its cells' looks.
  def self.blade_look(cards:, atlas:, size:, aspect:, lie:, weights:, lies:, crossed:, **look)
    least, most = span(lie)
    { blades: cards, length: size, tilt: most, cards: [*cells(atlas), aspect, least, crossed ? 1 : 0],
      cell_looks: cell_looks(atlas, weights, lies, lie), **look }
  end

  def self.span(lie) = lie.is_a?(Range) ? [lie.begin, lie.end] : [lie, lie]

  # Each cell's [weight, least lean, most lean], one after the other; none when neither weights: nor
  # lies: is given.
  def self.cell_looks(atlas, weights, lies, lie)
    return [] if weights.nil? && lies.nil?

    count = cells(atlas).reduce(:*)
    weights = per_cell(weights, count, 1, "weights")
    lies = per_cell(lies, count, lie, "lies")
    weights.zip(lies).flat_map { |weight, cell_lie| [weight, *span(cell_lie)] }
  end

  # One of a cell look for each of `count` cells: `list`, or `default` for every cell when nil.
  def self.per_cell(list, count, default, name)
    return Array.new(count, default) if list.nil?
    return list if list.is_a?(Array) && list.size == count

    raise ArgumentError, "GroundCover.field: #{name}: has one for each of the atlas's #{count} cells"
  end

  # An atlas's columns and rows.
  def self.cells(atlas)
    return atlas if atlas?(atlas)

    raise ArgumentError, "GroundCover.field: atlas: is [columns, rows]"
  end

  def self.atlas?(atlas) = atlas.is_a?(Array) && atlas.size == 2 && atlas.all? { |cells| cells?(cells) }
  def self.cells?(cells) = cells.is_a?(Integer) && cells.positive?

  def initialize(field)
    @field = field
  end

  # How many patches found ground to stand on.
  def count = @field.count

  # Takes the cards away: true the first time.
  def remove = @field.remove
end
