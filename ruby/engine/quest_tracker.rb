# Follows the quests for the object it is on, the player's hero (see quests.rb). Every frame it
# tells the quests when the hero comes within reach of a go_to objective's place (the nearest
# object of that name, or of a numbered copy's, within the objective's "radius"), and, where the
# quests are decided (offline, on the host), asks the game's checks (Quests.check). On this
# machine's hero it also shows where the tracked quest's objectives happen (see QuestMarkers).
#
#   find("Player").add_component(QuestTracker)
#   find("GameManager").add_component(QuestTracker, markers: false)   # for its checks only
#
# Settings: markers (false: this one shows none, as a tracker that is not on the hero should).
# On another machine's hero it does not look for places nor show them: that machine's own tracker
# does, and tells the host. A dedicated server, which has no hero, needs one on any object for its checks.
class QuestTracker < Behaviour
  def update(dt)
    Quests.__poll
    return unless mine?

    look_around
    QuestMarkers.__update(game_object, dt) if prop(:markers, true)
  end

  private

  # (A hero with no NetworkSync is this machine's.)
  def mine? = get_component(NetworkSync)&.mine? != false

  def look_around
    waiting = waiting_arrivals
    @reported = reported & waiting.map { |objective| report_key(objective) }
    objective, place = waiting.filter_map { |entry| arrival(entry) }.first
    # Reporting can change stages. Re-read the objectives next frame.
    reach(objective, place) if objective
  end

  def waiting_arrivals = Quests.active.flat_map(&:objectives).select { |objective| awaiting_arrival?(objective) }

  def awaiting_arrival?(objective) = objective.kind == :go_to && !objective.done?

  # The objective and the place reached, when the hero is within its radius of one and it has not
  # been told of yet; nil otherwise.
  def arrival(objective)
    return if reported?(objective)

    place = nearest_place(objective)
    [objective, place] if place && distance_to(place) <= objective.radius
  end

  # The nearest object the objective names, or a copy of it that Blender numbered ("Mill.001" for
  # "Mill"), as the quests count them.
  def nearest_place(objective)
    places = Scene.objects.select { |object| Quests.__same_name?(object.name, objective.target) }
    places.min_by { |place| distance_to(place) }
  end

  def distance_to(place) = transform.position.distance_to(place.transform.position)

  # (On a client, the host's answer comes a moment later: each place is told of once a stage.)
  def reported?(objective) = reported.include?(report_key(objective))

  # Told of by the name of the copy reached, as a defeat is.
  def reach(objective, place)
    key = report_key(objective)
    reported << key if Quests.reached(place.name)
  end

  def reported = @reported ||= []

  def report_key(objective) = [objective.quest.name, objective.quest.stage, objective.index]
end
