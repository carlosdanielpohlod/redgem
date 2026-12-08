# The river showcase: a steep forested valley down to a strong little river that leaves a ledge as
# a waterfall and runs on over a cascade. The valley was shaped in Blender round the points in
# river_paths.rb (tools/blender/build_river.py); here the water is laid along them, and the forest
# scattered over the valley's floor (in scenery, so the editor shows it before Play too).
class MainScene < SceneScript
  AREA = [Vector3[-70, 0, -80], Vector3[70, 0, 80]].freeze
  FIRS = 900
  FERNS = 2500
  BANK = { "Grass" => 1500, "Fern" => 900, "Shrub" => 200 }.freeze  # on the green banks
  BANK_SCALE = 0.45..0.9
  STONES = 90  # mossy stones on the wet ground by the water
  FIR_FADE = 6.0
  FIR_IMPOSTORS = 45.0  # meters out the firs are drawn as pictures of themselves

  def scenery = plant(find!("Valley"))
  def setup = lay_water

  # The river above the ledge, the waterfall off it, and the river below, over its cascade.
  def lay_water
    River.new(points: RiverPaths::UPPER, width: RiverPaths::UPPER_WIDTHS, speed: 1.4, name: "UpperRiver",
              sound: :river)
    Waterfall.new(points: RiverPaths::FALL, width: RiverPaths::FALL_WIDTH, speed: 1.8, pool: 4.0,
                  basin: RiverPaths::BASIN_RADIUS, sound: :waterfall)
    River.new(points: RiverPaths::LOWER, width: RiverPaths::LOWER_WIDTHS, speed: 1.6, name: "LowerRiver",
              sound: :river)
  end

  # Firs on the forest floor (not on its rocks or by the water), ferns under them, the banks green.
  def plant(valley)
    Scatter.place("Fir", count: FIRS, area: AREA, ground: valley, seed: 3, scale: 0.7..1.4, layer: "leaves",
                         least: 0.6, fade: FIR_FADE, impostor_from: FIR_IMPOSTORS)
    Scatter.place("Fern", count: FERNS, area: AREA, ground: valley, seed: 9, scale: 0.6..1.3, align: true,
                          layer: "leaves", least: 0.3)
    plant_banks(valley)
  end

  # Grass, ferns and shrubs on the banks, mossy stones on the wet ground at the water's edge.
  def plant_banks(valley)
    BANK.each_with_index do |(name, count), seed|
      Scatter.place(name, count: count, area: AREA, ground: valley, seed: 20 + seed, scale: BANK_SCALE, align: true,
                          layer: "moss", least: 0.4)
    end
    Scatter.place("MossyStones", count: STONES, area: AREA, ground: valley, seed: 31, scale: 0.4..0.9, layer: "wet",
                                 least: 0.4)
  end
end
