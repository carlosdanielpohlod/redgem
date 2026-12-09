# Where a shot lands decides what it does: one in the head kills at once, one in the leg does not.
# The shots are fired from a step in front of the bot, where no cover stands between, at the
# middle of the hit box of that part of its body.
SETTLE_FRAMES = 30
NEAR = 3.0                   # meters from the bot the shots are fired from
EYE_HEIGHT = 0.7             # meters above a capsule's middle the eyes are
ONE_FRAME = 1

SystemTest.define do |t|
  player = Scene.find!("Player")
  bot = Scene.find!("Bot")
  t.wait(SETTLE_FRAMES)
  toward_player = (player.transform.position - bot.transform.position).flat.normalized
  eye = bot.transform.position + toward_player * NEAR + Vector3.new(0, EYE_HEIGHT, 0)
  box = ->(bone) { Soldier.hitboxes_of(bot).find { |hitbox| hitbox.name.start_with?(bone) }.transform.position }
  hits = []
  Combat.on_hit { |hit| hits << hit }

  Combat.fire(Arena.my_key, eye, (box.call("LeftLeg") - eye).normalized)
  t.wait(ONE_FRAME)
  t.assert("a shot in the leg hurts the leg") { hits.last && hits.last[:region] == "leg" }
  t.assert("and leaves the bot standing") { bot.get_component(Health).hp == Health::MAX - Combat.damage_for(:leg) }

  Combat.fire(Arena.my_key, eye, (box.call("Head") - eye).normalized)
  t.wait(ONE_FRAME)
  t.assert("a shot in the head kills at once") { hits.last[:region] == "head" && bot.get_component(Health).dead? }

  Combat.fire(Arena.my_key, eye, (box.call("Head") - eye).normalized)
  t.wait(ONE_FRAME)
  t.assert("a shot at the fallen passes through them") { hits.size == 2 }
end
