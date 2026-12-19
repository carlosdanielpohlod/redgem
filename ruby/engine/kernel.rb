# Engine-wide Ruby constants.
module RedGem
  VERSION = "0.1.0".freeze
  # The largest number a setting may be (meters, degrees, seconds): past this, a setting is a
  # mistake, and would break the picture or the sums. Camera, Interactable and Perception hold
  # their settings to it, and the network holds an object's place to it.
  LARGEST_SETTING = 1_000_000.0
end

class Module
  # A constant nobody defined yet may be a class from the game's scripts: the first use of
  # `Pedestrian` loads scripts/pedestrian.rb, so scripts never have to require each other.
  def const_missing(name)
    return Object.const_get(name) if __require_class(name.to_s)

    raise NameError.new("uninitialized constant #{name}", name)
  end
end
