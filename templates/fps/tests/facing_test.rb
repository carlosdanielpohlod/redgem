# Each fighter's soldier faces the way the fighter looks: the player's the way its eyes aim, the
# bot's the way it walks (its forward). Its left hip is on its left, so a soldier turned the other
# way would run backwards and fight with its back to its foe.
SETTLE_FRAMES = 30
UP = Vector3.new(0, 1, 0)
AHEAD = 0.8                  # the least cosine between where the body faces and where the fighter looks

# A hip joint: the thigh bone a thigh's hit box hangs from. (Not the hit box itself, which swings
# forward and back down the thigh as the soldier runs.)
def hip(fighter, side) = Soldier.hitboxes_of(fighter).find { |box| box.name.start_with?("#{side}UpLeg") }.parent

# The way a fighter's soldier faces, level: square to the line from its right hip to its left.
def facing(fighter)
  across = hip(fighter, "Left").transform.position - hip(fighter, "Right").transform.position
  across.flat.normalized.cross(UP)
end

def looking(fighter) = (fighter.get_component(FpsPlayer)&.aim || fighter.transform.forward).flat.normalized

SystemTest.define do |t|
  t.wait(SETTLE_FRAMES)
  %w[Player Bot].each do |name|
    fighter = Scene.find!(name)
    t.assert("#{name}'s soldier faces the way it looks") { facing(fighter).dot(looking(fighter)) > AHEAD }
  end
end
