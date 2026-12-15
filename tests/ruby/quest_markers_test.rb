# Where the tracked quest's objectives are shown (quest_markers.rb, quest_markers_marks.rb), without
# a game: a pointer's place on the edge of the screen, and the marks worked out through a stand-in
# camera at the origin that looks down -z, on a screen WIDTH by HEIGHT, with a stand-in wall that
# rays hit when it is up. Also on a client, whose quests are the host's.
class QuestMarkersTest < RedGemTest::Case
  WIDTH = 800
  HEIGHT = 600
  MARGIN = 50
  FOCAL = 400.0           # units across the screen a meter at a meter's distance takes
  # Someone or something of the scene, as the markers see it.
  Thing = Struct.new(:transform, :name, :children)
  class Thing
    def __with_children = [self] + Array(children).flat_map(&:__with_children)
  end
  Spot = Struct.new(:position, :right, :forward)
  PLACES = { "Well" => Vector3.new(0, -1.5, -10), "Baker" => Vector3.new(0, -1.5, 10),
             "Wolf" => Vector3.new(0, -1.5, -20) }.freeze
  # Foxes only Blender's numbered copies are left of, and one that is not a fox.
  COPIES = { "Fox.002" => Vector3.new(0, -1.5, -30), "Fox.001" => Vector3.new(0, -1.5, -12),
             "Foxglove" => Vector3.new(0, -1.5, -5) }.freeze
  BUCKET = Thing.new(Spot.new(Vector3.new(0, -1.0, -10)), "Bucket")   # what the well holds
  CAMERA = Thing.new(Spot.new(Vector3.zero, Vector3.right, Vector3.forward))
  NEAR_PLANE = 0.1        # meters: nearer, the stand-in camera shows nothing, as the engine's

  ERRAND = {
    "title" => "errand.title", "start" => "go",
    "stages" => {
      "go" => { "text" => "errand.go", "objectives" => [
        { "go_to" => "Well", "text" => "errand.well" },
        { "collect" => "water", "text" => "errand.water" },
        { "deliver" => "water", "to" => "Baker", "text" => "errand.deliver" },
        { "defeat" => "Wolf", "text" => "errand.wolf" }
      ], "next" => "done" },
      "done" => { "text" => "errand.done", "end" => true }
    }
  }.freeze
  HUNT = {
    "title" => "hunt.title", "start" => "hunt",
    "stages" => {
      "hunt" => { "text" => "hunt.go", "objectives" => [{ "defeat" => "Fox", "count" => 2, "text" => "hunt.fox" }],
                  "next" => "done" },
      "done" => { "text" => "hunt.done", "end" => true }
    }
  }.freeze
  HERO = Thing.new(Spot.new(Vector3.zero))
  WALL = Thing.new(Spot.new(Vector3.new(0, 0, -5)))
  FROZEN = 0.0

  def setup
    Network.pretend_client = false
    Physics.knock_down
    [Quests, QuestMarkers].each(&:__scene_reset)
    QuestMarkers.enabled = true
    QuestMarkers.reset_style
    GameVariables.replace({})
    Quests.track(nil)
    { "errand" => ERRAND, "hunt" => HUNT }.each { |name, quest| define(name, quest) }
  end

  def define(name, quest) = Quests.instance_variable_get(:@definitions)[name] = Quests::Definition.new(name, quest)

  def marks
    QuestMarkers.__update(HERO, FROZEN)
    QuestMarkers.marks
  end

  def floated_well = PLACES["Well"] + (Vector3.up * QuestMarkers::STYLE[:height])

  def kinds = marks.map { |mark| mark.objective.kind }

  def mark_of(target) = marks.find { |mark| [mark.objective.target, mark.objective.recipient].include?(target) }

  def test_a_pointer_sits_on_the_edge_on_the_way_to_its_place
    assert_equal [WIDTH - MARGIN, HEIGHT / 2], QuestMarkers.edge_point([1.0, 0.0], WIDTH, HEIGHT, MARGIN)
    assert_equal [WIDTH / 2, MARGIN], QuestMarkers.edge_point([0.0, -1.0], WIDTH, HEIGHT, MARGIN)
    diagonal = Math.sqrt(0.5)
    x, y = QuestMarkers.edge_point([-diagonal, diagonal], WIDTH, HEIGHT, MARGIN)
    assert_in_delta HEIGHT - MARGIN, y, 1e-3, "the screen is wider than tall: a diagonal meets the bottom"
    assert_in_delta WIDTH / 2 - (HEIGHT / 2 - MARGIN), x, 1e-3
  end

  def test_a_margin_larger_than_the_screen_puts_the_pointer_in_the_middle
    assert_equal [WIDTH / 2, HEIGHT / 2], QuestMarkers.edge_point([1.0, 0.0], WIDTH, HEIGHT, WIDTH)
  end

  def test_a_point_is_on_the_screen_inside_its_edges_and_not_behind
    assert QuestMarkers.on_screen?([0, HEIGHT], WIDTH, HEIGHT)
    refute QuestMarkers.on_screen?([WIDTH + 1, 0], WIDTH, HEIGHT)
    refute QuestMarkers.on_screen?(nil, WIDTH, HEIGHT)
  end

  def test_nothing_shows_before_a_quest_is_under_way
    assert_equal [], marks
  end

  def test_go_to_deliver_and_defeat_objectives_are_marked_and_collect_is_not
    Quests.start(:errand)
    assert_equal %i[go_to deliver defeat], kinds
  end

  def test_a_marker_behind_a_wall_is_dimmed
    Quests.start(:errand)
    refute mark_of("Well").hidden
    Physics.wall = WALL
    assert mark_of("Well").hidden
    refute mark_of("Baker").hidden, "a pointer is never behind a wall"
  end

  def test_the_wall_check_sees_through_the_hero_and_the_place_and_stops_short_of_the_marker
    Quests.start(:errand)
    mark_of("Well")
    ray = Physics.rays.first
    assert_equal [HERO, PLACES["Well"]], [ray[:ignore][0], ray[:ignore][1].transform.position]
    assert_in_delta floated_well.length - QuestMarkers::WALL_GAP, ray[:reach]
  end

  def test_what_the_place_holds_is_not_a_wall_in_front_of_it
    Quests.start(:errand)
    Physics.wall = BUCKET
    refute mark_of("Well").hidden
  end

  def test_a_foe_only_numbered_copies_are_left_of_is_marked_at_the_nearest
    Quests.start(:hunt)
    Quests.track(:hunt)
    fox = marks.first
    assert_equal :defeat, fox.objective.kind
    assert_in_delta COPIES["Fox.001"].length, fox.meters, 1e-4, "Fox.001, the nearest fox (not Foxglove)"
  end

  def test_the_game_can_hide_markers_behind_walls_or_show_them_as_any_other
    Quests.start(:errand)
    Physics.wall = WALL
    QuestMarkers.style(walls: :hide)
    assert_nil mark_of("Well")
    assert_equal %i[deliver], kinds, "pointers stay"
    QuestMarkers.style(walls: :show)
    refute mark_of("Well").hidden
    assert_raises(ArgumentError) { QuestMarkers.style(walls: :maybe) }
  end

  def test_a_place_in_front_is_a_marker_over_it
    Quests.start(:errand)
    well = mark_of("Well")
    refute well.pointer
    assert_equal [WIDTH / 2, HEIGHT / 2], [well.x, well.y], "a marker floats its height over the place"
    assert_in_delta PLACES["Well"].length, well.meters
  end

  def test_a_place_behind_the_camera_is_a_pointer_at_the_bottom_edge
    Quests.start(:errand)
    baker = mark_of("Baker")
    assert baker.pointer
    assert_equal QuestMarkers::DOWN, baker.direction
    assert_in_delta HEIGHT - QuestMarkers::STYLE[:margin], baker.y
  end

  def test_a_place_off_to_the_side_points_from_that_edge
    Quests.start(:errand)
    QuestMarkers.locate { |objective| Vector3.new(100, -1.5, -10) if objective.kind == :go_to }
    well = mark_of("Well")
    assert well.pointer
    assert_in_delta WIDTH - QuestMarkers::STYLE[:margin], well.x
    assert_in_delta HEIGHT / 2, well.y
  end

  def test_a_place_too_near_for_the_camera_to_show_is_marked_in_the_middle
    Quests.start(:errand)
    QuestMarkers.locate { |objective| Vector3.new(0, -1.5, -NEAR_PLANE / 2) if objective.kind == :go_to }
    well = mark_of("Well")
    refute well.pointer
    assert_equal [WIDTH / 2, HEIGHT / 2], [well.x, well.y]
  end

  def test_a_done_objective_is_no_longer_marked
    Quests.start(:errand)
    Quests.reached("Well")
    assert_equal %i[deliver defeat], kinds
  end

  def test_the_game_can_turn_them_off
    Quests.start(:errand)
    QuestMarkers.enabled = false
    assert_equal [], marks
  end

  def test_the_game_can_restyle_them_and_draw_them_itself
    Quests.start(:errand)
    assert_equal 30, QuestMarkers.style(size: 30)[:size]
    assert_raises(ArgumentError) { QuestMarkers.style(colour: :red) }
    drawn = []
    QuestMarkers.draw { |mark| drawn << mark.objective.kind }
    QuestMarkers.__update(HERO, 1.0)
    assert_equal %i[go_to deliver defeat], drawn
  end

  def test_on_a_client_they_follow_the_hosts_quests
    GameVariables.replace({ "quest.errand" => "go", "quest.errand#0" => 1 })   # as the host told them
    Network.pretend_client = true
    assert_equal %i[deliver defeat], kinds
  ensure
    Network.pretend_client = false
  end
end

# The engine as the markers see it, through QuestMarkersTest's stand-ins.
class << Camera
  def main = QuestMarkersTest::CAMERA

  # (Nil behind the camera, as the engine's.)
  def world_to_screen(point)
    depth = -point.z
    return nil if depth < QuestMarkersTest::NEAR_PLANE

    [QuestMarkersTest::WIDTH / 2 + point.x / depth * QuestMarkersTest::FOCAL,
     QuestMarkersTest::HEIGHT / 2 - point.y / depth * QuestMarkersTest::FOCAL]
  end
end

class << Scene
  def find(name)
    place = QuestMarkersTest::PLACES[name]
    place && QuestMarkersTest::Thing.new(QuestMarkersTest::Spot.new(place), name, held_by(name))
  end

  def objects
    QuestMarkersTest::COPIES.map { |name, place| QuestMarkersTest::Thing.new(QuestMarkersTest::Spot.new(place), name) }
  end

  def held_by(name) = name == "Well" ? [QuestMarkersTest::BUCKET] : []
end

# Rays hit the wall while it is up, unless they see through it; each ray is kept.
class << Physics
  attr_accessor :wall, :rays

  def knock_down
    self.wall = nil
    self.rays = []
  end

  def raycast(origin, direction, max_distance = 1000.0, _skip = nil, layers: nil, ignore: nil) # rubocop:disable Lint/UnusedMethodArgument
    (self.rays ||= []) << { origin: origin, direction: direction, reach: max_distance, ignore: ignore }
    seen_through = Array(ignore).include?(wall)
    wall && !seen_through ? { object: wall, distance: max_distance * 0.5 } : nil
  end
end

class << UI
  def width = QuestMarkersTest::WIDTH
  def height = QuestMarkersTest::HEIGHT
end

class << Network
  attr_accessor :pretend_client

  def online? = pretend_client == true
  def host? = pretend_client != true
end
