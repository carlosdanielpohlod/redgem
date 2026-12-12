# Sets a scene up from Ruby when it loads: which behaviours run on which objects, and with what
# settings. The engine looks for scripts/<scene>_scene.rb ("main" is the game's scene.glb) and
# calls `setup` once the scene's objects exist, before any behaviour starts.
#
#   class MainScene < SceneScript
#     def scenery
#       Scatter.place("Tree", count: 2_000, area: WOOD, ground: find!("Ground"), seed: 7)
#     end
#
#     def setup
#       find("Player").add_component(Player, speed: 6.0)
#       find_all("coin").each { |coin| coin.add_component(Coin) }
#     end
#   end
#
# `scenery` lays what is only drawn (Scatter.place's trees, plants and stones) and runs before
# setup. The editor runs it too, without Play, on a copy of the scene, so the copies show while
# the level is built: there nothing else of the game is there (Scene.spawn and
# Scene.spawn_prefab give nil, Grass.field places none, River.new, Waterfall.new and
# Terrain.paint_by_rules raise), and setup never runs.
#
# Blender says what is in the scene and where; this says what it does. Behaviours can still be
# attached in Blender with the `script` property: both ways work together.
class SceneScript
  def scenery; end
  def setup; end

  def find(name) = Scene.find(name)
  def find_all(tag) = Scene.find_all(tag)

  # Like find, for objects the scene cannot work without.
  def find!(name) = Scene.find!(name, wanted_by: self.class)

  def self.__run(klass)
    script = __checked(klass).new
    script.scenery
    script.setup
  end

  # The editor's: the scenery alone, and whether the class has one of its own (else nothing is laid).
  def self.__scenery(klass) = __checked(klass).new.scenery

  def self.__lays_scenery?(klass)
    own = __checked(klass).ancestors.take_while { |ancestor| ancestor != SceneScript }
    # (mruby's method_defined? takes no inherit flag.)
    own.any? { |ancestor| ancestor.instance_methods(false).include?(:scenery) } # rubocop:disable Style/ModuleMemberExistenceCheck
  end

  def self.__checked(klass)
    raise TypeError, "#{klass} must inherit from SceneScript" unless klass <= SceneScript

    klass
  end
end
