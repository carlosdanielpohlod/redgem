# PredictedCharacter's bookkeeping on the player's machine, with a character and a NetworkSync that
# only remember what they are told. The machines themselves are tested in
# tests/integration/prediction_test.cpp.
class PredictedCharacterTest < RedGemTest::Case
  ORIGIN = Vector3.new(0, 0, 0)
  FALLING = Vector3.new(0, -3, 0)
  FAR = Vector3.new(2, 0, 0)       # further than SMOOTH_DISTANCE
  NEAR = Vector3.new(0.2, 0, 0)    # within it

  # A character that keeps where it is put and how it is stepped.
  class Character
    attr_accessor :velocity, :position
    attr_reader :placed, :simulated

    def initialize
      @position = ORIGIN
      @velocity = ORIGIN
      @placed = []
      @simulated = []
    end

    def state=(state)
      @placed << state
      @position = state[:position]
    end

    def simulate(seconds, move:, jump:) = @simulated << [seconds, move, jump]
  end

  Sync = Struct.new(:acked_input, :__latest_position, :__poses_heard)
  Carrier = Struct.new(:character, :transform)
  Place = Struct.new(:character) do
    def position = character.position
  end

  def predicted(character = Character.new)
    behaviour = PredictedCharacter.new
    behaviour.instance_variable_set(:@game_object, Carrier.new(character, Place.new(character)))
    behaviour.start
    behaviour.move { |command, _dt| { move: Vector3.new(command, 0, 0) } }
    behaviour
  end

  def test_only_what_was_numbered_is_kept_and_half_a_second_at_most
    behaviour = predicted
    behaviour.__send__(:keep_sent, nil, 1)
    most = behaviour.__send__(:most_sent)
    (most + 3).times { |seq| behaviour.__send__(:keep_sent, seq + 1, 1) }
    sent = behaviour.instance_variable_get(:@sent)
    assert_equal most, sent.size
    assert_equal 4, sent.first.first
  end

  # Two commands sent, the second as the character fell; the host's pose acks the first.
  def sent_twice(character)
    behaviour = predicted(character)
    behaviour.__send__(:keep_sent, 1, 1)
    character.velocity = FALLING
    behaviour.__send__(:keep_sent, 2, 1)
    behaviour.instance_variable_set(:@sync, Sync.new(1, FAR, 1))
    behaviour
  end

  def test_a_replay_starts_at_the_speed_the_first_command_after_the_pose_was_made_at
    character = Character.new
    behaviour = sent_twice(character)
    behaviour.__send__(:replay, Time.fixed_delta)
    assert_equal FALLING, character.placed.last[:velocity]
    assert_equal 1, character.simulated.size
  end

  # Shown at the origin, put `there` by the host's pose.
  def settle_at(behaviour, character, there)
    character.position = there
    behaviour.__send__(:settle, ORIGIN)
  end

  def test_a_jump_over_a_large_difference_drops_what_was_left_to_smooth_out
    character = Character.new
    behaviour = predicted(character)
    settle_at(behaviour, character, NEAR)
    assert behaviour.instance_variable_get(:@correction)
    settle_at(behaviour, character, FAR)
    assert_nil behaviour.instance_variable_get(:@correction)
    assert_equal 2, behaviour.corrections
    assert_equal 1, behaviour.snaps
  end
end
