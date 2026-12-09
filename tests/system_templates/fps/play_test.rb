# A game just made from the fps template, in a window: the player walks forward, looks around with
# the right stick, and the yard, the bot and the HUD are there.
SETTLE_FRAMES = 30
WALK_FRAMES = 60             # a second
MIN_WALK = 3.0               # meters a second of walking takes the player, at least
TURN_FRAMES = 30
MIN_TURN = 45.0              # degrees the stick turns the player in that time, at least
FULL_TILT = 1.0
DEGREES_PER_RADIAN = 180.0 / Math::PI

SystemTest.define do |t|
  player = Scene.find!("Player")
  t.wait(SETTLE_FRAMES)
  t.screenshot("start")
  start = player.transform.position
  t.hold(:w, frames: WALK_FRAMES)
  t.assert("W walks forward") { (player.transform.position - start).flat.length > MIN_WALK }

  before = player.transform.forward
  t.tilt(:right_x, FULL_TILT, frames: TURN_FRAMES)
  turned = -> { Math.acos(before.dot(player.transform.forward).clamp(-1.0, 1.0)) * DEGREES_PER_RADIAN }
  t.assert("the right stick turns the player") { turned.call > MIN_TURN }
  t.assert("the bot is in the yard") { Scene.find("Bot")&.get_component(Health)&.alive? }
  t.screenshot("walked")
end
