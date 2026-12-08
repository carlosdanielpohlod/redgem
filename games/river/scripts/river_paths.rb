# Written by tools/blender/build_river.py: the ground was shaped round these points.
module RiverPaths
  UPPER = [
    Vector3[-16.0, 13.9, -78.0],
    Vector3[-11.0, 13.7, -60.0],
    Vector3[-5.0, 13.4, -42.0],
    Vector3[-1.5, 13.15, -27.0],
    Vector3[0.0, 13.0, -16.0]
  ].freeze
  UPPER_WIDTHS = [5.0, 5.0, 4.5, 4.0, 4.5].freeze
  FALL = [
    Vector3[0.0, 13.0, -16.0],
    Vector3[0.0, 6.0, -13.0]
  ].freeze
  FALL_WIDTH = 4.5
  LOWER = [
    Vector3[0.0, 6.0, -17.0],
    Vector3[0.5, 5.95, -9.0],
    Vector3[2.5, 5.7, 1.0],
    Vector3[2.0, 5.5, 7.0],
    Vector3[0.0, 4.1, 12.0],
    Vector3[-2.5, 3.8, 18.0],
    Vector3[-4.0, 3.5, 32.0],
    Vector3[-2.0, 3.2, 50.0],
    Vector3[3.0, 2.9, 78.0]
  ].freeze
  LOWER_WIDTHS = [9.0, 8.0, 5.5, 3.5, 3.5, 5.0, 6.0, 6.0, 6.0].freeze
end
