# How QuestMarkers (see quest_markers.rb) works out its marks, and draws them: each objective under
# way of the tracked quest that has a place is seen through the main camera; one the screen shows
# is a marker there, another a pointer at the edge on the way to it (to its side, and down, for one
# behind the camera).
module QuestMarkers
  class << self
    private

    def shown? = enabled && !Network.server? && !Camera.main.nil?

    def walls_known?(changes) = WALLS.include?(changes.fetch(:walls, STYLE[:walls]))

    def current_marks(hero)
      quest = Quests.tracked
      return [] unless quest

      quest.objectives.reject(&:done?).filter_map { |objective| mark_of(objective, hero) }
    end

    def mark_of(objective, hero)
      place = place_of(objective, hero)
      point = place.respond_to?(:transform) ? place.transform.position : place
      return nil unless point

      mark = mark_at(objective, point, hero.transform.position.distance_to(point))
      solid = [hero, place].select { |thing| thing.respond_to?(:transform) }
      walled(mark, point, solid.flat_map { |thing| with_children(thing) })
    end

    # Where an objective happens: where the game says (an object or a point), or the object it
    # names; nil when neither is.
    def place_of(objective, hero) = @locate&.call(objective) || named_place(objective, hero)

    # What a wall check sees through for a thing: it and what it carries (a hero's sword, a foe's
    # hit boxes).
    def with_children(thing) = thing.respond_to?(:__with_children) ? thing.__with_children : [thing]

    # A marker with something solid between the camera and it: dimmed, or not shown (style walls:).
    # The hero and the place itself are not in the way.
    def walled(mark, point, ignored)
      return mark if mark.pointer || @style[:walls] == :show || !behind_wall?(point, ignored)

      @style[:walls] == :hide ? nil : mark.__hide
    end

    def behind_wall?(point, ignored)
      eye = Camera.main.transform.position
      spot = point + Vector3.up * @style[:height]
      reach = eye.distance_to(spot) - WALL_GAP
      reach.positive? && !Physics.raycast(eye, (spot - eye).normalized, reach, ignore: ignored).nil?
    end

    def named_place(objective, hero)
      name = PLACED.key?(objective.kind) ? objective.__send__(PLACED.fetch(objective.kind)) : nil
      name && (Scene.find(name) || nearest_copy(name, hero.transform.position))
    end

    # The nearest object named as a copy Blender numbered ("Wolf.001" for "Wolf"), as the quests
    # count them: one that is left once the first is gone.
    def nearest_copy(name, from)
      copies = Scene.objects.select { |object| Quests.__same_name?(object.name, name) }
      copies.min_by { |object| object.transform.position.distance_to(from) }
    end

    # A marker where the camera shows the place (in the middle when it is too near to show), else a
    # pointer at the edge.
    def mark_at(objective, point, meters)
      spot = screen_spot(point)
      seen = on_screen?(spot, UI.width, UI.height)
      return Mark.new(objective: objective, x: spot[0], y: spot[1], meters: meters) if seen

      direction = spot ? toward(spot, UI.width, UI.height) : behind(point)
      x, y = edge_point(direction, UI.width, UI.height)
      Mark.new(objective: objective, x: x, y: y, meters: meters, pointer: true, direction: direction)
    end

    def screen_spot(point)
      spot = Camera.world_to_screen(point + Vector3.up * @style[:height])
      too_near?(spot, point) ? [UI.width * HALF, UI.height * HALF] : spot
    end

    # The way from the middle of a screen to a point on (or past) it, as [x, y] of length 1.
    def toward(spot, width, height) = unit(spot[0] - width * HALF, spot[1] - height * HALF)

    # Whether a point the camera does not show is in front of it all the same: nearer than its near
    # plane (it is shown in the middle of the screen).
    def too_near?(spot, point)
      camera = Camera.main.transform
      spot.nil? && (point - camera.position).dot(camera.forward).positive?
    end

    # The way to a point behind the camera: to its side, and down.
    def behind(point)
      camera = Camera.main.transform
      offset = point - camera.position
      unit(offset.dot(camera.right), offset.length * HALF)
    end

    # How far a pointer may sit from the middle of a side `length` long, `margin` inside its ends.
    def room(length, margin) = [length * HALF - margin, 0].max

    def unit(across, down)
      length = Math.sqrt(across * across + down * down)
      length < NEAR ? DOWN : [across / length, down / length]
    end

    def paint(mark)
      return @draw.call(mark) if @draw

      UI.shifted(alpha: mark.hidden ? HIDDEN_ALPHA : 1.0) { paint_engines(mark) }
    end

    def paint_engines(mark)
      size = mark.pointer ? @style[:pointer_size] : @style[:size]
      @style[:image] ? picture(mark, size) : dots(mark, size)
      label(mark, size) if @style[:distance]
    end

    # (A faint one has no dark ring: under its faint dot, the ring would darken it.)
    def dots(mark, size)
      dot(mark.x, mark.y, size + RING, RING_COLOR) unless mark.hidden
      dot(mark.x, mark.y, size, @style[:color])
      tip(mark, size) if mark.pointer
    end

    # (On the pointer's side toward its place.)
    def tip(mark, size)
      reach = (size + TIP) * HALF
      dot(mark.x + mark.direction[0] * reach, mark.y + mark.direction[1] * reach, TIP, @style[:color])
    end

    def picture(mark, size)
      UI.image(@style[:image], x: mark.x - size * HALF, y: mark.y - size * HALF, width: size, height: size)
    end

    def label(mark, size)
      text = I18n.t(DISTANCE, meters: mark.meters.round)
      UI.text(text, x: mark.x, y: mark.y + size * HALF + LABEL_GAP, size: LABEL_SIZE, align: :center)
    end

    def dot(x, y, size, color)
      UI.rect(x: x - size * HALF, y: y - size * HALF, width: size, height: size, color: color, radius: size * HALF)
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :shown?, :walls_known?, :current_marks, :mark_of, :place_of, :with_children, :walled, :behind_wall?,
            :named_place, :nearest_copy, :mark_at, :screen_spot, :toward, :too_near?, :behind, :room, :unit, :paint,
            :paint_engines, :dots, :tip, :picture, :label, :dot
  end
end
