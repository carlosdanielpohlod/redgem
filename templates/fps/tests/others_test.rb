# Another player's soldier (copied from SoldierRed or SoldierBlue, as Arena does when someone joins)
# stands where its capsule's middle is, with its feet on the floor and its hit boxes on its body.
SETTLE_FRAMES = 30
POSE_FRAMES = 30                        # its Idle clip fades in from the rest pose
MIDDLE = Vector3.new(4, Teams::FEET, 4) # a capsule's middle on the floor
HEAD_ABOVE_MIDDLE = 0.3..0.9            # meters above that middle the head's hit box is

SystemTest.define do |t|
  t.wait(SETTLE_FRAMES)
  copy = Scene.spawn(Arena::SOLDIERS[Teams::BLUE], physics: false, name: "hero-2")
  copy.transform.position = MIDDLE
  t.wait(POSE_FRAMES)
  body = Soldier.body_of(copy)
  t.assert("the copy carries a soldier") { !body.nil? }
  t.assert("whose feet are on the floor") { body.transform.position.y.abs < Teams::FEET / 2 }
  head = Soldier.hitboxes_of(copy).find { |hitbox| hitbox.name.start_with?("Head") }
  t.assert("and whose head is a head high") { HEAD_ABOVE_MIDDLE.cover?(head.transform.position.y - MIDDLE.y) }
end
