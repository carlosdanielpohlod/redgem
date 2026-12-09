# Input commands (network_inputs.rb), on one machine with no game: its own commands go straight
# to its own take_input, as the host's own player's do. Two machines are tested in
# tests/integration/multiplayer_test.cpp.
class NetworkInputsTest < RedGemTest::Case
  STEP = { move: [0.0, 1.0], jump: false }.freeze
  BURST = 10 # commands that arrive together
  TOO_LONG = "x" * (Network::MAX_INPUT_BYTES + 1)
  JUST_TOO_LONG = "x" * (Network::MAX_INPUT_BYTES - 3) # fits alone (with its 3-byte head), not with its number

  def setup = Network.__send__(:forget_inputs, nil)

  def teardown = Network.__send__(:forget_inputs, nil)

  def me = Network.id

  def dropped(kind) = Network.input_stats[kind]

  def test_commands_are_numbered_from_one_and_taken_in_order
    assert_equal 1, Network.input(STEP)
    assert_equal 2, Network.input(:fire)
    assert_equal [1, STEP], Network.take_input(me)
    assert_equal [2, :fire], Network.take_input(me)
    assert_nil Network.take_input(me)
  end

  def test_a_command_taken_is_acked_and_no_longer_pending
    3.times { Network.input(STEP) }
    assert_equal [1, 2, 3], Network.pending_inputs.map(&:first)
    Network.take_input(me)
    assert_equal 1, Network.input_acked
    assert_equal [2, 3], Network.pending_inputs.map(&:first)
  end

  def test_a_repeat_is_dropped_and_counted
    before = dropped(:old)
    Network.__send__(:keep_input, 7, 5, STEP)
    Network.__send__(:keep_input, 7, 5, STEP)
    assert_equal before + 1, dropped(:old)
    assert_equal [5, STEP], Network.take_input(7)
    assert_nil Network.take_input(7)
  end

  def test_a_command_that_comes_after_a_newer_one_takes_its_place
    before = dropped(:old)
    Network.__send__(:keep_input, 7, 6, STEP)
    Network.__send__(:keep_input, 7, 5, STEP)
    assert_equal before, dropped(:old)
    assert_equal [5, 6], [Network.take_input(7)[0], Network.take_input(7)[0]]
  end

  def test_a_command_older_than_one_taken_is_dropped
    Network.__send__(:keep_input, 7, 6, STEP)
    Network.take_input(7)
    before = dropped(:old)
    Network.__send__(:keep_input, 7, 5, STEP)
    assert_equal before + 1, dropped(:old)
    assert_nil Network.take_input(7)
  end

  def test_a_command_older_than_those_skipped_is_dropped
    BURST.times { |i| Network.__send__(:keep_input, 7, i + 2, STEP) }
    Network.take_input(7)
    before = dropped(:old)
    Network.__send__(:keep_input, 7, 1, STEP)
    assert_equal before + 1, dropped(:old)
  end

  def test_a_command_older_than_those_overflowed_is_dropped
    most = (Network::MAX_QUEUED_INPUT_SECONDS / Time.fixed_delta).ceil
    (most + 4).times { |i| Network.__send__(:keep_input, 7, i + 1, STEP) }
    before = dropped(:old)
    Network.__send__(:keep_input, 7, 2, STEP)
    assert_equal before + 1, dropped(:old)
  end

  def test_a_command_half_a_second_older_than_the_newest_is_dropped
    most = (Network::MAX_QUEUED_INPUT_SECONDS / Time.fixed_delta).ceil
    Network.__send__(:keep_input, 7, most + 5, STEP)
    before = dropped(:old)
    Network.__send__(:keep_input, 7, 5, STEP)
    Network.__send__(:keep_input, 7, 6, STEP)
    assert_equal before + 1, dropped(:old)
  end

  def test_with_more_waiting_than_the_catch_up_the_oldest_are_skipped
    before = dropped(:caught_up)
    BURST.times { |i| Network.__send__(:keep_input, 7, i + 1, STEP) }
    skipped = BURST - Network::INPUT_CATCH_UP
    assert_equal [skipped + 1, STEP], Network.take_input(7)
    assert_equal before + skipped, dropped(:caught_up)
  end

  def test_the_host_keeps_half_a_second_of_steps_for_a_machine
    most = (Network::MAX_QUEUED_INPUT_SECONDS / Time.fixed_delta).ceil
    before = dropped(:overflow)
    (most + 4).times { |i| Network.__send__(:keep_input, 7, i + 1, STEP) }
    assert_equal before + 4, dropped(:overflow)
    assert_equal most, Network.instance_variable_get(:@inputs)[7].size
  end

  def test_a_command_too_long_to_travel_is_refused_where_it_is_made
    error = assert_raises(ArgumentError) { Network.input(TOO_LONG) }
    assert error.message.include?("at most #{Network::MAX_INPUT_BYTES}")
  end

  def test_a_command_is_measured_with_its_number_as_the_host_measures_it
    assert Network.__input_bytes(JUST_TOO_LONG) <= Network::MAX_INPUT_BYTES
    assert_raises(ArgumentError) { Network.input(JUST_TOO_LONG) }
    assert_equal 1, Network.input(STEP)
  end

  def test_a_host_through_a_relay_refuses_a_long_command_and_counts_it
    before = dropped(:oversized)
    Network.__send__(:keep_received_input, 7, [1, TOO_LONG])
    assert_equal before + 1, dropped(:oversized)
    assert_nil Network.take_input(7)
  end

  def test_an_ack_only_counts_from_the_host_and_never_goes_back
    2.times { Network.input(STEP) }
    Network.__send__(:receive_input_ack, 2, 5)
    assert_equal 0, Network.input_acked
    Network.__send__(:receive_input_ack, 2, Network::HOST)
    Network.__send__(:receive_input_ack, 1, Network::HOST)
    assert_equal 2, Network.input_acked
    assert_equal [], Network.pending_inputs
  end

  def test_a_machine_that_leaves_takes_its_commands_along
    Network.__send__(:keep_input, 7, 1, STEP)
    Network.__send__(:forget_inputs_of, 7)
    assert_nil Network.take_input(7)
    Network.__send__(:keep_input, 7, 1, STEP) # (its numbers start again)
    assert_equal [1, STEP], Network.take_input(7)
  end
end
