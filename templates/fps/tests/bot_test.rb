# The bot sees the player standing in the open in front of it and fires at them; left alone, the
# player falls and blue wins the round.
SETTLE_FRAMES = 30
FIGHT_FRAMES = 900           # fifteen seconds
IN_FRONT = 6.0               # meters ahead of the bot the player stands, nothing between them

SystemTest.define do |t|
  player = Scene.find!("Player")
  bot = Scene.find!("Bot")
  t.wait(SETTLE_FRAMES)
  player.transform.position = bot.transform.position + bot.transform.forward.flat.normalized * IN_FRONT
  health = player.get_component(Health)
  t.wait_until(frames: FIGHT_FRAMES) { health.hp < Health::MAX }
  t.assert("the bot finds the player and hurts them") { health.hp < Health::MAX }
  t.wait_until(frames: FIGHT_FRAMES) { health.dead? }
  t.wait(1)
  t.assert("blue wins the round") { GameVariables[:winner] == "blue" && Match.score(Teams::BLUE) == 1 }
end
