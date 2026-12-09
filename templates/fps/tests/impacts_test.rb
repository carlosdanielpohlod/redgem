# A shot throws sparks, chips and dust off the ground where it lands; a shot leaving the gun
# flashes and smokes. (Its hole is not checked: `redgem check` runs the tests with no window, where
# no mark is laid.)
SETTLE_FRAMES = 30
DOWN = Vector3.new(0, -1, 0)
REACH = 10.0                 # meters below the eyes the ground is looked for
GROUND = %i[default].freeze  # the world's layer: the ray passes through the player's own body

SystemTest.define do |t|
  player = Scene.find!("Player").get_component(FpsPlayer)
  t.wait(SETTLE_FRAMES)
  ground = Physics.raycast(player.eye_position, DOWN, REACH, layers: GROUND)
  t.assert("the player stands on the ground") { ground }
  bits = Particles.count
  Impacts.land(ground[:point], ground[:normal])
  thrown = [Impacts::SPARKS, Impacts::CHIPS, Impacts::DUST].sum { |look| look[:count] }
  t.assert("a landed shot throws sparks, chips and dust") { Particles.count >= bits + thrown }

  bits = Particles.count
  Impacts.flash(player.eye_position + player.aim, player.aim)
  t.assert("a shot leaving the gun flashes and smokes") do
    Particles.count >= bits + Impacts::FLASH[:count] + Impacts::SMOKE[:count]
  end
end
