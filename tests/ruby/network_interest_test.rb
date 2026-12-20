# Interest management as the prelude sees it, outside any game: the radius a host tells the
# others' objects within. The machines themselves are tested in
# tests/integration/network_session_test.cpp.
class NetworkInterestTest < RedGemTest::Case
  RADIUS = 60.0

  def setup
    Network.interest_radius = 0
  end

  def teardown
    Network.interest_radius = 0
  end

  def test_the_radius_is_kept_and_has_its_limits
    assert_in_delta 0.0, Network.interest_radius
    Network.interest_radius = RADIUS
    assert_in_delta RADIUS, Network.interest_radius
    Network.interest_radius = Network::MOST_INTEREST_RADIUS
    assert_in_delta Network::MOST_INTEREST_RADIUS, Network.interest_radius
    assert_raises(ArgumentError) { Network.interest_radius = -1 }
    assert_raises(ArgumentError) { Network.interest_radius = Network::MOST_INTEREST_RADIUS + 1 }
  end
end
