# The river showcase: a steep forested valley down to a strong little river that leaves a ledge as
# a waterfall and runs on over a cascade. The valley was shaped in Blender round the points in
# river_paths.rb (tools/blender/build_river.py); here the water is laid along them, and the forest
# scattered over the valley's floor.
class MainScene < SceneScript
  AREA = [Vector3[-70, 0, -80], Vector3[70, 0, 80]].freeze
  FIRS = 900
  FERNS = 2500

  def setup
    valley = find!("Valley")
    lay_water
    plant(valley)
  end

  # The river above the ledge, the waterfall off it, and the river below, over its cascade.
  def lay_water
    River.new(points: RiverPaths::UPPER, width: RiverPaths::UPPER_WIDTHS, speed: 1.4, name: "UpperRiver",
              sound: :river)
    Waterfall.new(points: RiverPaths::FALL, width: RiverPaths::FALL_WIDTH, speed: 1.8, pool: 4.0,
                  sound: :waterfall)
    River.new(points: RiverPaths::LOWER, width: RiverPaths::LOWER_WIDTHS, speed: 1.6, name: "LowerRiver",
              sound: :river)
  end

  # Firs on the forest floor (not on its rocks or by the water), ferns under them.
  def plant(valley)
    Scatter.place("Fir", count: FIRS, area: AREA, ground: valley, seed: 3, scale: 0.7..1.4, layer: "leaves",
                         least: 0.6)
    Scatter.place("Fern", count: FERNS, area: AREA, ground: valley, seed: 9, scale: 0.6..1.3, align: true,
                          layer: "leaves", least: 0.3)
  end
end
