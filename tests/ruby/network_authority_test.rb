# NetworkSync's authority: who moves an object, its owner or the host from the owner's input
# commands (authority: :host). The machines themselves are tested in
# tests/integration/multiplayer_test.cpp.
class NetworkAuthorityTest < RedGemTest::Case
  STEP = { move: 1.0 }.freeze
  KEY = "hero".freeze
  STILL = [0.0, 0.0, 0.0].freeze
  # The object it is on: one with no Blender properties of its own.
  Carrier = Struct.new(:name, :props)

  def setup = Network.__send__(:forget_inputs, nil)

  def teardown = Network.__send__(:forget_inputs, nil)

  def synced(settings = {})
    sync = NetworkSync.new
    sync.__configure(settings)
    sync.instance_variable_set(:@game_object, Carrier.new("Hero", {}))
    sync
  end

  def test_its_owner_moves_an_object_unless_told
    assert_equal :owner, synced.authority
    assert_equal false, synced.host_driven?
    assert_equal :host, synced(authority: :host).authority
    assert_equal :host, synced(authority: "host").authority # (as a scene's settings say it)
  end

  def test_an_authority_that_is_neither_leaves_it_to_its_owner
    assert_equal :owner, synced(authority: :server).authority
  end

  def test_the_host_believes_only_its_own_poses_of_what_it_drives
    driven = synced(authority: :host, owner: 2)
    assert_equal Network::HOST, driven.mover
    assert_equal 2, synced(owner: 2).mover
  end

  def test_out_of_a_game_this_machine_moves_it_and_its_acks_are_the_commands_it_took
    driven = synced(authority: :host)
    driven.owner = Network.id
    assert driven.moves?
    2.times { Network.input(STEP) }
    Network.take_input(Network.id)
    assert_equal 1, driven.acked_input
  end

  def test_an_ack_counts_only_from_the_host_and_only_on_what_it_drives
    driven = synced(authority: :host, owner: 2)
    driven.__take_acked(4, 2)
    assert_nil driven.instance_variable_get(:@acked_input)
    driven.__take_acked(4, Network::HOST)
    assert_equal 4, driven.instance_variable_get(:@acked_input)
    owned = synced(owner: 2)
    owned.__take_acked(4, Network::HOST)
    assert_nil owned.instance_variable_get(:@acked_input)
  end

  def test_a_pose_may_carry_an_acked_input_number_after_its_animation
    assert Network::Said.placement?([KEY, STILL, STILL, nil, 3])
    assert Network::Said.placement?([KEY, STILL, STILL])
    assert_equal false, Network::Said.placement?([KEY, STILL, STILL, nil, 0])
    assert_equal false, Network::Said.placement?([KEY, STILL, STILL, nil, "3"])
    assert_equal false, Network::Said.placement?([KEY, STILL, STILL, nil, 3, 4])
  end

  def test_what_the_host_took_of_a_machine_goes_with_it
    Network.__send__(:keep_input, 7, 1, STEP)
    Network.take_input(7)
    assert_equal 1, Network.__applied_input(7)
    Network.__send__(:forget_inputs_of, 7)
    assert_equal 0, Network.__applied_input(7)
  end
end
