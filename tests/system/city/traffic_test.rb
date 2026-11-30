# The city runs on its own: cars drive, lights alternate, cars stop at red, the camera orbits.
# (Played at FRAME_RATE, each frame a tenth of a second of game: the same 18 s of the city, drawn
# in a sixth of the frames. Drawing is what a frame costs, many times over on a computer with no
# graphics card, as the CI's runners are.)
FRAME_RATE = 10
WARMUP_SECONDS = 0.5
OBSERVE_SECONDS = 18  # longer than a full avenue + street light cycle
WARMUP_FRAMES = (WARMUP_SECONDS * FRAME_RATE).round
OBSERVE_FRAMES = OBSERVE_SECONDS * FRAME_RATE
MIN_DRIVEN = 5.0
MIN_CAMERA_TRAVEL = 2.0
EXPECTED_MOVING_CARS = 8
STOPPED_SPEED = 0.1
WHEELS_PER_CAR = 4

SystemTest.define do |t|
  t.frame_rate = FRAME_RATE
  cars = Scene.find_all(:car)
  t.assert("#{EXPECTED_MOVING_CARS} moving cars") { cars.size == EXPECTED_MOVING_CARS }
  controller = TrafficController.instance
  camera = Camera.main
  t.wait(WARMUP_FRAMES)
  t.screenshot("city_start")

  starts = cars.map { |car| car.transform.position }
  camera_start = camera.transform.position
  phases = []
  stopped_at_red = false
  OBSERVE_FRAMES.times do
    phases << controller.green_axis
    stopped_at_red ||= cars.any? { |car| car.get_component(TrafficCar).speed < STOPPED_SPEED }
    t.wait
  end
  t.screenshot("city_later")

  driven = cars.zip(starts).count { |car, start| car.transform.position.distance_to(start) > MIN_DRIVEN }
  t.assert("most cars drove") { driven > cars.size / 2 }
  t.assert("both roads got a green light") { phases.include?("avenue") && phases.include?("street") }
  t.assert("some car waited") { stopped_at_red }
  t.assert("the camera orbits") { camera.transform.position.distance_to(camera_start) > MIN_CAMERA_TRAVEL }
  t.assert("every car rolls on four wheels (spare tires excluded)") do
    cars.all? { |car| car.children.count { |child| TrafficCar.rolling_wheel?(child) } == WHEELS_PER_CAR }
  end
end
