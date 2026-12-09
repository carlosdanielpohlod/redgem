# A round against the bot: the player looks at it and fires until it falls, red wins the round,
# and the next round brings everyone back. Run every test of the game with `redgem check . --run-tests`.
SETTLE_FRAMES = 30           # everyone lands on the floor first
FIRE_FRAMES = 300            # five seconds of fire at most
PAUSE_FRAMES = 360           # the pause between rounds, and some
CHEST = 0.45                 # meters above a capsule's middle

SystemTest.define do |t|
  player = Scene.find!("Player")
  bot = Scene.find!("Bot")
  t.wait(SETTLE_FRAMES)
  t.assert("the first round is on") { GameVariables[:round] == 1 && GameVariables[:winner].nil? }
  t.assert("and its clock runs") { Match.seconds_left < Match::ROUND_SECONDS }

  bot_health = bot.get_component(Health)
  aim = -> { player.get_component(FpsPlayer).look_at(bot.transform.position + Vector3.new(0, CHEST, 0)) }
  FIRE_FRAMES.times do
    break if bot_health.dead?

    aim.call
    t.hold_button(:right_bumper, frames: 1)
  end
  t.assert("the bot falls to the player's fire") { bot_health.dead? }
  t.wait(1)
  t.assert("red wins the round") { GameVariables[:winner] == "red" && Match.score(Teams::RED) == 1 }

  t.wait_until(frames: PAUSE_FRAMES) { GameVariables[:round] == 2 }
  t.assert("the next round heals the bot") { bot_health.hp == Health::MAX }
  t.assert("and stands it up") { !Soldier.body_of(bot).animation.clip.end_with?("Death") }
  t.assert("and gives the player a full magazine") { player.get_component(Weapon).rounds == Weapon::MAGAZINE }
end
