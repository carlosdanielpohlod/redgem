# Network::Said: what arrives from other machines about objects, checked before it is used.
module Network
  # What other machines say about objects, checked before any of it is used: whoever sent it may
  # not be running this game's code. What does not fit is ignored.
  module Said
    MAX_PEERS = 64            # machines in one game, the host included (net::kMaxPeers)
    RECORD_SIZE = 6           # parts of a spawn record: key, template, owner, position, rotation, authority
    SYNC_SIZE = 3             # parts of what says where an object is: key, position, rotation
    POSE_EXTRAS = 2           # what may follow them: its animation, and the acked input number
    ANIMATION_SIZE = 4        # parts of what says what its animation does: fade, weight, own clip, mixed clip
    CLIP_SIZE = 5             # parts of a clip: name, time, speed, loops, plays
    MAX_CLIP_NAME_SIZE = 64   # bytes in a clip's name, as a pose carries it
    GRAPH_SIZE = 5           # blend, remaining fade, playing, source clips, destination clips
    WEIGHTED_CLIP_SIZE = 2    # clip and normalized weight
    MAX_BLEND_CLIPS = 4      # corners of a two-dimensional blend on each side of a fade
    WEIGHT_TOLERANCE = 0.0001
    VECTOR_SIZE = 3           # numbers a position or a rotation travels as: x, y, z
    MAX_KEY_SIZE = 128        # bytes in the key of an object on the network (a spawned one, any NetworkSync)
    MAX_COUNT_DIGITS = 9      # in the number such a key ends with
    MAX_DISTANCE = 1_000_000.0   # meters from the middle of a level (or degrees of a turn) an object can be at
    INTERACTION_SIZE = 2      # parts of what asks the host for a use: the actor's key, the target's
    LEVEL_SIZE = 2            # parts of a change of level: its number, the level's name
    MAX_LEVEL_NAME_SIZE = 256 # bytes in a level's name, as a change carries it

    class << self
      # A spawn record with every part of its kind.
      def record?(record) = list?(record, RECORD_SIZE) && right_parts?(record)

      # What asks the host for a use (see Interaction): two names objects go by.
      def interaction?(data) = list?(data, INTERACTION_SIZE) && data.all? { |key| object_key?(key) }

      # A name an object goes by on the network: a key, or (an object with no NetworkSync) its name.
      def object_key?(key) = key.is_a?(String) && !key.empty? && key.bytesize <= MAX_KEY_SIZE

      # An array of exactly so many things.
      def list?(value, size) = value.is_a?(Array) && value.size == size

      def right_parts?(record)
        key, template, owner, position, rotation, authority = record
        [key, template].all?(String) && peer_id?(owner) && places?(position, rotation) && authority?(authority)
      end

      # Where a spawned object starts, when its record says.
      def places?(position, rotation) = [position, rotation].compact.all? { |part| vector?(part) }

      # Who moves an object (see NetworkSync#authority), as a spawn record says it.
      def authority?(authority) = NetworkSync::AUTHORITIES.include?(authority)

      def peer_id?(owner) = owner.is_a?(Integer) && owner.between?(HOST, MAX_PEERS)

      # Three numbers an object can be at, or be turned by.
      def vector?(part) = list?(part, VECTOR_SIZE) && part.all? { |number| reachable?(number) }

      # (Infinity and what is not a number compare as false, so they are out too.)
      def reachable?(number) = number.is_a?(Numeric) && number.abs <= MAX_DISTANCE

      # Where an object is, as its mover sends it: [key, position, rotation], what its animation does
      # after them when that came along (or nil), and the acked input number on one the host moves
      # for a player.
      def placement?(data) = sync_size?(data) && pose_parts?(*data)

      def pose_parts?(key, position, rotation, animation = nil, acked = nil)
        key.is_a?(String) && vector?(position) && vector?(rotation) && pose_extras?(animation, acked)
      end

      def pose_extras?(animation, acked) = no_or_animation?(animation) && (acked.nil? || sequence?(acked))
      def sync_size?(data) = data.is_a?(Array) && data.size.between?(SYNC_SIZE, SYNC_SIZE + POSE_EXTRAS)
      def no_or_animation?(part) = part.nil? || animation?(part)

      # [fade, weight, own clip, mixed clip]: seconds of fade (none below 0), a weight from 0 to 1,
      # and clips or nils. What is out of those would only be refused further on, every frame.
      def animation?(part)
        return false unless animation_size?(part)

        fade, weight, own, layer, graph = part
        animation_values?(fade, weight, own, layer) && compatible_graph?(graph, own)
      end

      def animation_size?(part) = list?(part, ANIMATION_SIZE) || list?(part, ANIMATION_SIZE + 1)

      def animation_values?(fade, weight, own, layer)
        fade?(fade) && weight?(weight) && no_or_clip?(own) && no_or_clip?(layer)
      end

      def compatible_graph?(graph, own) = graph.nil? || (own.nil? && graph?(graph))

      def graph?(part)
        return false unless list?(part, GRAPH_SIZE)

        blend, remaining, playing, from, to = part
        graph_values?(blend, remaining, playing) && graph_sides?(from, to) && graph_fade?(blend, remaining, from)
      end

      def graph_values?(blend, remaining, playing)
        boolean?(playing) && weight?(blend) && fade?(remaining)
      end

      def boolean?(value) = [true, false].include?(value)

      def graph_sides?(from, to)
        weighted_side?(from) && weighted_side?(to) && !to.empty?
      end

      def graph_fade?(blend, remaining, from)
        return blend == 1 && remaining.zero? if from.empty?

        blend < 1.0 && remaining.positive?
      end

      def weighted_side?(side)
        return false unless weighted_entries?(side)

        side.empty? || normalized_weights?(side)
      end

      def weighted_entries?(side)
        side.is_a?(Array) && side.size <= MAX_BLEND_CLIPS && side.all? { |entry| weighted_clip?(entry) }
      end

      def normalized_weights?(side)
        (side.inject(0.0) { |sum, entry| sum + entry[1] } - 1.0).abs <= WEIGHT_TOLERANCE
      end

      def weighted_clip?(entry)
        list?(entry, WEIGHTED_CLIP_SIZE) && clip?(entry[0]) && weight?(entry[1])
      end

      def fade?(fade) = reachable?(fade) && fade >= 0
      def weight?(weight) = reachable?(weight) && weight.between?(0, 1)
      def no_or_clip?(clip) = clip.nil? || clip?(clip)

      # [name, time, speed, loops, plays]: a name that is not empty, two numbers, two flags.
      def clip?(clip)
        return false unless list?(clip, CLIP_SIZE)

        name, time, speed, *flags = clip
        clip_name?(name) && clip_values?(time, speed, flags)
      end

      def clip_values?(time, speed, flags)
        numbers?([time, speed]) && time >= 0 && flags.all? { |flag| boolean?(flag) }
      end

      def clip_name?(name) = bounded_text?(name, MAX_CLIP_NAME_SIZE)
      def numbers?(list) = list.all? { |number| reachable?(number) }

      # A change of level, as the host orders it: [change, name].
      def level?(data) = list?(data, LEVEL_SIZE) && data[0].is_a?(Integer) && level_name?(data[1])

      def level_name?(name) = bounded_text?(name, MAX_LEVEL_NAME_SIZE)

      # A text that is not empty, and at most `most` bytes long.
      def bounded_text?(text, most) = text.is_a?(String) && !text.empty? && text.bytesize <= most

      # Whether `key` is one `maker` gives what it spawns from `template`: "Ball#2.7" is the
      # seventh thing machine 2 spawned. Nothing else is a spawned object's key, so no machine
      # can take a key another one's objects go by, now or later.
      def key_of?(key, template, maker)
        start = "#{template}##{maker}."
        key.size <= MAX_KEY_SIZE && key.start_with?(start) && count?(key[start.size, key.size])
      end

      # A count as it is written into a key: digits, with no sign and no zero in front.
      def count?(text) = text.size.between?(1, MAX_COUNT_DIGITS) && text.to_i.positive? && text.to_i.to_s == text
    end
  end
end
