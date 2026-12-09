# The fps arena demo is playable: the round is on, W walks the player out of its spawn, the scanned
# props stand in the way of shots, and the player brings the bot down and wins the round. Pictures
# of the yard as the player sees it.
SETTLE_FRAMES = 60
WALK_FRAMES = 60
MIN_WALK = 3.0                  # meters a second of walking takes the player, at least
FIRE_FRAMES = 300               # five seconds of fire at most
CHEST = 0.45                    # meters above a capsule's middle
COVER = "concrete_road_barrier1A".freeze  # a barrier on the red half: PROPS[1] of build_arena.py, copy A
COVER_HEIGHT = 0.4              # meters above the floor the shot at it flies
SHOT_FROM = 3.0                 # meters in front of the barrier the shot is fired from
MIN_PROPS = 30                  # scanned props that collide, both halves
PROP_HALVES = %w[A B].freeze     # a prop copy is named model, its index in PROPS, then its half
DIGITS = ("0".."9")

def prop_copy?(name) = PROP_HALVES.include?(name[-1]) && DIGITS.cover?(name[-2])

def colliding_prop?(object) = object.props[:collider] == "box" && prop_copy?(object.name)

SystemTest.define do |t|
  player = Scene.find!("Player")
  bot = Scene.find!("Bot")
  t.wait(SETTLE_FRAMES)
  t.screenshot("spawn")
  t.assert("the round is on") { GameVariables[:round] == 1 }
  t.assert("the yard has its props") { Scene.objects.count { |object| colliding_prop?(object) } > MIN_PROPS }

  # The bot fires at the player from across the yard: one of its shots in the head would end the
  # round before the player's fire does, so the player takes no damage here.
  player_health = player.get_component(Health)
  def player_health.take(_amount, attacker:) = attacker
  start = player.transform.position
  t.hold(:w, frames: WALK_FRAMES)
  t.assert("W walks the player out") { (player.transform.position - start).flat.length > MIN_WALK }

  cover = Scene.find!(COVER).transform.position + Vector3.new(0, COVER_HEIGHT, 0)
  from = cover + Vector3.new(0, 0, SHOT_FROM)
  hit = Physics.raycast(from, (cover - from).normalized, SHOT_FROM * 2, layers: Combat::WORLD_LAYERS)
  t.assert("a barrier stops a shot") { hit && hit[:object].name == COVER }

  health = bot.get_component(Health)
  FIRE_FRAMES.times do
    break if health.dead?

    player.get_component(FpsPlayer).look_at(bot.transform.position + Vector3.new(0, CHEST, 0))
    t.hold_button(:right_bumper, frames: 1)
  end
  t.screenshot("firing")
  t.assert("the bot falls to the player's fire") { health.dead? }
  t.wait(1)
  t.assert("red wins the round") { GameVariables[:winner] == "red" }
end
