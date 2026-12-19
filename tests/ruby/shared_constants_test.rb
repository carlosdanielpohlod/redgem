# The numbers and names a game and the engine must agree on are the engine's own, defined once
# in C++ and handed to Ruby (see network_bindings.cpp, dialogue_bindings.cpp, quest_bindings.cpp):
# a script reads them where it always did, and they cannot drift from the engine's.
class SharedConstantsTest < RedGemTest::Case
  def test_the_ports_machines_meet_on
    assert_equal 7777, Network::DEFAULT_PORT
    assert_equal 7778, Network::DEFAULT_RELAY_PORT
    assert_equal 7776, Network::DISCOVERY_PORT
  end

  def test_whom_a_message_goes_to_and_how_many_machines_one_game_holds
    assert_equal 0, Network::EVERYONE
    assert_equal 1, Network::HOST
    assert_equal 64, Network::MAX_PEERS
  end

  def test_what_a_machines_input_commands_are_called
    assert_equal "$input", Network::INPUT
    assert_equal "$input_ack", Network::INPUT_ACK
    assert Network::INPUT.frozen?
    assert Network::INPUT_ACK.frozen?
  end

  def test_what_a_variable_may_be_called_and_hold
    assert_equal 64, GameVariables::MAX_NAME_SIZE
    assert_equal 1024, GameVariables::MAX_TEXT_SIZE
  end

  def test_the_largest_number_a_setting_may_be_is_one_number_everywhere
    assert_equal 1_000_000.0, RedGem::LARGEST_SETTING
    assert_equal RedGem::LARGEST_SETTING, Camera::LARGEST
    assert_equal RedGem::LARGEST_SETTING, Interactable::LARGEST
    assert_equal RedGem::LARGEST_SETTING, Perception::LARGEST
    assert_equal RedGem::LARGEST_SETTING, Network::Said::MAX_DISTANCE
  end

  def test_how_much_a_quest_may_count_and_how_long_a_nodes_id_may_be
    assert_equal 1_000_000, Quests::MAX_COUNT
    assert_equal 128, Dialogue::MAX_NODE_SIZE
    assert_equal Dialogue::MAX_NODE_SIZE, Network::Said::MAX_NODE_SIZE
  end
end
