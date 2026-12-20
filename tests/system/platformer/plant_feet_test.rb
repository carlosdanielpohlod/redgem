# A character (the first tree, for the test) with two legs (copies of another tree, one under the
# other) stands with one foot on a step, its feet planted, and then without.
SETTLE_FRAMES = 30
PLANT_FRAMES = 60          # more than the feet's easing
HIPS = Vector3.zero                  # meters from the tree's origin, its middle
SIDE = Vector3.new(0.4, 0, 0)
SHIN = Vector3.new(0, -0.45, -0.1)
FOOT = Vector3.new(0, -0.45, 0.1)
ANKLE = 0.1                          # meters of a foot over its sole
CLOSE = 0.02                         # meters
SOLE = -1.0                          # meters from the tree's origin to the ground
LEGS = { "Left" => -1, "Right" => 1 }.freeze

def refused?
  yield
  false
rescue ArgumentError
  true
end

SystemTest.define do |t|
  tree = Scene.find("Tree1")
  t.wait(SETTLE_FRAMES)
  tree.transform.rotation = Vector3.zero
  at = tree.transform.position
  bone = lambda do |name, parent, place|
    Scene.spawn("Tree2", physics: false, parent: parent, name: name, position: place, rotation: Vector3.zero)
  end
  hips = bone.call("Hips", tree, at + HIPS)
  feet = LEGS.map do |side, way|
    thigh = bone.call("#{side}Thigh", hips, at + HIPS + SIDE * way)
    shin = bone.call("#{side}Shin", thigh, thigh.transform.position + SHIN)
    bone.call("#{side}Foot", shin, shin.transform.position + FOOT)
  end
  over_ground = lambda do |foot|
    hit = Physics.raycast(foot.transform.position + Vector3.up, Vector3.down, 5.0, ignore: [tree])
    foot.transform.position.y - hit[:point].y
  end
  pose = feet.map { |foot| foot.transform.position.y }

  tree.animation.plant_feet(sole: SOLE)
  t.wait(PLANT_FRAMES)
  t.assert("each foot stands on what is under it") do
    feet.all? { |foot| (over_ground.call(foot) - ANKLE).abs < CLOSE }
  end
  t.assert("it says they are planted") { tree.animation.feet_planted? }
  t.assert("feet with no legs are refused") { refused? { tree.animation.plant_feet(bones: ["Hips"]) } }

  tree.animation.lift_feet
  t.wait(PLANT_FRAMES)
  t.assert("the feet are back in their pose") do
    feet.zip(pose).all? { |foot, height| (foot.transform.position.y - height).abs < CLOSE }
  end
  t.assert("and lifted") { !tree.animation.feet_planted? }
end
