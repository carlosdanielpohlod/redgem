# The blaster: an empty magazine reloads by itself, once, and is full when the reload ends.
SETTLE_FRAMES = 30
ONE_FRAME = 1
FRAMES_PER_SECOND = 60
SPARE_FRAMES = 10

SystemTest.define do |t|
  weapon = Scene.find!("Player").get_component(Weapon)
  t.wait(SETTLE_FRAMES)
  weapon.instance_variable_set(:@rounds, 0)
  t.wait(ONE_FRAME)
  t.assert("an empty magazine reloads") { weapon.reloading? }

  t.wait((Weapon::RELOAD_SECONDS * FRAMES_PER_SECOND).ceil + SPARE_FRAMES)
  t.assert("and is full when the reload ends") { weapon.rounds == Weapon::MAGAZINE }
  t.assert("with no second reload after it") { !weapon.reloading? }
end
