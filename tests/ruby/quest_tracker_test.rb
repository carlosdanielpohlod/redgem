# Reaching a place can advance the quest while the tracker is looking at its objectives. The
# hero stands at the origin; the scene holds the places each test names, at the spots it gives.
class QuestTrackerTest < RedGemTest::Case
  # A place of the scene, as the tracker sees it.
  Thing = Struct.new(:name, :transform)
  Spot = Struct.new(:position)

  class << self
    attr_accessor :places
  end
  self.places = {}

  WALK = { "title" => "t", "start" => "path", "stages" => {
    "path" => { "text" => "t", "objectives" => [
      { "go_to" => "Mill", "text" => "t" }, { "collect" => "flour", "text" => "t" }
    ], "next" => "done" },
    "done" => { "text" => "t", "end" => true }
  } }.freeze

  def setup
    Network.pretend_client = false
    Network.forget_sent
    self.class.places = {}
    define_walk
  end

  def define_walk
    Quests.__scene_reset
    GameVariables.replace({})
    Quests.instance_variable_get(:@definitions)["walk"] = Quests::Definition.new("walk", WALK)
  end

  # A tracker on a hero at the origin, looking round once.
  def look_around
    tracker = QuestTracker.allocate
    def tracker.transform = QuestTrackerTest::Spot.new(Vector3.zero)
    tracker.__send__(:look_around)
  end

  def go_to = Quests[:walk].objectives.first

  def test_a_tracker_reaches_the_last_open_objective_without_reading_the_old_stage_again
    self.class.places = { "Mill" => Vector3.new(1, 0, 0) }
    Quests.start(:walk)
    Quests.collected(:flour)
    arrival = go_to
    look_around
    assert Quests[:walk].complete?
    assert_equal "Mill", arrival.target
    assert_equal 0, arrival.progress
  end

  def test_a_numbered_copy_of_the_place_counts_when_no_object_has_the_exact_name
    self.class.places = { "Mill.001" => Vector3.new(10, 0, 0), "Mill.002" => Vector3.new(1, 0, 0) }
    Quests.start(:walk)
    look_around
    assert go_to.done?, "Mill.002 is within the radius, though no Mill is left"
  end

  def test_a_numbered_copy_counts_though_the_exact_name_is_far_away
    self.class.places = { "Mill" => Vector3.new(10, 0, 0), "Mill.001" => Vector3.new(1, 0, 0) }
    Quests.start(:walk)
    look_around
    assert go_to.done?
  end

  def test_a_copy_beyond_the_radius_and_one_not_numbered_do_not_count
    self.class.places = { "Mill.001" => Vector3.new(10, 0, 0), "Mill.annex" => Vector3.new(1, 0, 0),
                          "Millstone" => Vector3.zero }
    Quests.start(:walk)
    look_around
    refute go_to.done?
  end

  def test_a_client_tells_the_host_the_name_of_the_nearest_copy_it_reached
    self.class.places = { "Mill.001" => Vector3.new(1.5, 0, 0), "Mill.002" => Vector3.new(1, 0, 0),
                          "Mill.annex" => Vector3.zero }
    Quests.start(:walk)
    Network.pretend_client = true
    look_around
    assert_equal [[Network::QUEST_REPORT, ["go_to", "Mill.002", nil, 1], :host]], Network.sent
    refute go_to.done?, "the host counts it"
  end
end

# The scene as the tracker sees it: the places the test named.
class << Scene
  def objects
    QuestTrackerTest.places.map do |name, at|
      QuestTrackerTest::Thing.new(name, QuestTrackerTest::Spot.new(at))
    end
  end
end

# This machine pretending to be a client: what it tells the host is written down instead.
class << Network
  attr_accessor :pretend_client
  attr_reader :sent

  def online? = pretend_client == true
  def host? = pretend_client != true

  def __deliver(name, data, to)
    (@sent ||= []) << [name, data, to]
    true
  end

  def forget_sent = @sent = []
end
