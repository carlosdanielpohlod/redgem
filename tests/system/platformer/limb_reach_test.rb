# A character (the first tree, for the test) with an arm (copies of another tree, one under the
# other) puts its hand on a point, on an object that moves, and lets go.
SETTLE_FRAMES = 30
REACH_FRAMES = 30         # more than the reach's easing
SHOULDER = Vector3.new(0, 1.5, 0)     # meters from the tree's origin
UPPER_ARM = Vector3.new(0, -0.5, 0.1)
FOREARM = Vector3.new(0, -0.5, -0.1)
IN_REACH = Vector3.new(0.3, 1.3, -0.5)
STEP = Vector3.new(0, 0.2, 0)         # meters the held object moves
CLOSE = 0.01                          # meters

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
  at = tree.transform.position + SHOULDER
  bone = lambda do |name, parent, place|
    Scene.spawn("Tree2", physics: false, parent: parent, name: name, position: place, rotation: Vector3.zero)
  end
  shoulder = bone.call("Shoulder", tree, at)
  elbow = bone.call("Elbow", shoulder, at + UPPER_ARM)
  hand = bone.call("Hand", elbow, at + UPPER_ARM + FOREARM)
  pose = hand.transform.position
  point = tree.transform.position + IN_REACH

  tree.animation.reach(point, bone: "Hand")
  t.wait(REACH_FRAMES)
  t.assert("the hand is on the point") { (hand.transform.position - point).length < CLOSE }
  t.assert("it says it reaches") { tree.animation.reaching?(bone: "Hand") }

  grip = Scene.spawn("Tree2", physics: false, name: "Grip", position: point, rotation: Vector3.zero)
  tree.animation.reach(grip, bone: hand, pole: at + Vector3.back, rotation: Vector3.zero)
  grip.transform.position = point + STEP
  t.wait(REACH_FRAMES)
  t.assert("the hand follows the object") { (hand.transform.position - point - STEP).length < CLOSE }

  t.assert("a bone with no limb is refused") { refused? { tree.animation.reach(point, bone: "Shoulder") } }
  t.assert("so is a part of the limb") { refused? { tree.animation.reach(elbow, bone: "Hand") } }
  t.assert("and a weight over 1") { refused? { tree.animation.reach(point, bone: "Hand", weight: 2.0) } }

  tree.animation.let_go(bone: "Hand")
  t.wait(REACH_FRAMES)
  t.assert("the hand is back in its pose") { (hand.transform.position - pose).length < CLOSE }
  t.assert("and let go") { !tree.animation.reaching?(bone: "Hand") }
end
