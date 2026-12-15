# The engine's Ruby treats `&.` as every Ruby does: it skips the one call after it on nil, not the
# rest of the chain, so `a&.b.c` calls `c` on nil and `a&.b&.c` is how a chain stays safe.
class SafeNavigationTest < RedGemTest::Case
  def nothing = nil

  def test_safe_navigation_skips_its_call_on_nil
    assert_nil nothing&.length
  end

  def test_the_call_after_it_is_still_made_on_nil
    assert_raises(NoMethodError) { nothing&.length.succ } # rubocop:disable Lint/SafeNavigationChain
  end

  def test_each_link_of_a_safe_chain_is_safe
    assert_nil nothing&.length&.succ
  end
end
