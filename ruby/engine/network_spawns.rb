# Network.spawn: objects made on every machine in the game, each moved by the machine that owns it.
module Network
  @spawned = {}      # key => { template:, owner:, object: }
  @spawnable = []    # the templates other machines may make this one spawn
  @spawn_count = 0   # what this machine spawned so far: the keys it gives end with it
  @despawned_away = []   # keys of this machine's objects that went while it was reconnecting

  class << self
    # Copies a template (see Scene.spawn) on every machine in the game, now and for whoever joins
    # later. The copy belongs to `owner`: that machine moves it, with its physics, and the others
    # watch it move (it gets a NetworkSync, and no physics there). It goes away with its owner.
    # With authority: :host, the host moves it (and has its physics) from its owner's input commands
    # (see NetworkSync's authority).
    # A machine has only so many at a time, and so does a game (MAX_SPAWNS_PER_PEER, MAX_SPAWNS):
    # past that nothing is made, here or anywhere, and nil comes back.
    def spawn(template, owner: id, position: nil, rotation: nil, authority: :owner)
      check_authority(authority)
      return refuse_spawn(template, owner) unless room_for?(owner)

      allow_spawn(template)
      record = [next_key(template), template.to_s, owner, position&.to_a, rotation&.to_a, authority.to_s]
      __deliver(SPAWN, record, :all)
      place(record)
    end

    # Other machines may only make this one spawn templates it spawns itself, `prefab = true`
    # objects, and the ones named here.
    def allow_spawn(*templates)
      templates.each { |template| @spawnable << template.to_s unless @spawnable.include?(template.to_s) }
    end

    # This machine's spawned objects go with its level: the others are told (those changing level
    # with it have none of them any more).
    def __despawn_mine
      mine = keys_spawned_by(id)
      __deliver(DESPAWN, mine, :all) if __despawns?(mine)
    end

    # Whether there are others to tell that these keys are gone.
    def __despawns?(keys) = online? && keys.any?

    private

    def check_authority(authority)
      return if Said.authority?(authority.to_s)

      raise ArgumentError, "Network.spawn: authority #{authority.inspect} is not :owner or :host"
    end

    def refuse_spawn(template, owner)
      Debug.warn("Network.spawn(#{template}): machine #{owner} or the game has all the spawned objects it may")
      nil
    end

    def enter_game(_peer)
      @my_id = id
      @despawned_away = []
      adopt_local_objects
    end

    def next_key(template)
      @spawn_count += 1
      "#{template}##{id}.#{@spawn_count}"
    end

    # What `owner` has spawned: [key, entry] pairs.
    def spawned_by(owner) = @spawned.to_a.select { |_key, entry| entry[:owner] == owner }

    def keys_spawned_by(owner) = spawned_by(owner).map(&:first)

    def place(record)
      key, template, owner, position, rotation, authority = record
      return @spawned[key][:object] if @spawned[key]

      physics = spawned_body?(owner, authority)
      object = Scene.spawn(template, position: position && Vector3[*position],
                                     rotation: rotation && Vector3[*rotation], physics: physics)
      object.add_component(NetworkSync, owner: owner, key: key, authority: authority.to_sym)
      @spawned[key] = { template: template, owner: owner, object: object, authority: authority }
      object
    end

    # Whether this machine gives a spawned object its physics: the one that moves it (the host for
    # one it drives, its owner otherwise), and the owner of one the host drives, which predicts it
    # (see PredictedCharacter). Alone, every one.
    def spawned_body?(owner, authority)
      return true unless __in_game?

      owner == id || (authority == "host" && host?)
    end

    def record_of(key, entry)
      transform = entry[:object].transform
      [key, entry[:template], entry[:owner], transform.position.to_a, transform.rotation.to_a, entry[:authority]]
    end

    # This machine just got into a game: what it spawned while in none becomes its own there, under
    # names nobody else uses, and the others are told.
    def adopt_local_objects
      spawned_by(LOCAL).each { |key, entry| adopt(key, entry) if entry[:object].alive? }
    end

    def adopt(local_key, entry)
      @spawned.delete(local_key)
      entry[:owner] = id
      key = next_key(entry[:template])
      @spawned[key] = entry
      entry[:object].get_component(NetworkSync).assign(owner: id, key: key)
      __deliver(SPAWN, record_of(key, entry), :all)
    end

    def remove_objects_of(peer)
      keys_spawned_by(peer).each { |key| remove(key) }
    end

    # A new host was elected in a room on a relay (was: its id before): what it owned is the
    # host's now, and what the old host owned stays the host's, so the new host moves both and
    # the others follow it. (A spawned copy the new host only watched has no physics body of its
    # own here: it moves as its scripts move it, and its poses go out from where it is.)
    def take_over_objects(was)
      take_over_spawned(was)
      @synced.each_value { |sync| sync.owner = HOST if sync.owner == was }
      count_past_old_host_keys if host?
    end

    def take_over_spawned(was)
      @spawned.each_value do |entry|
        next unless entry[:owner] == was

        entry[:owner] = HOST
        entry[:object].get_component(NetworkSync).owner = HOST
      end
    end

    # Keys this machine gives end with its count, under the host's id now: past every key the
    # old host gave, so a new object is nobody else's.
    def count_past_old_host_keys
      @my_id = id
      taken = @spawned.keys.filter_map { |key| key[/#\#{HOST}\.(\d+)\z/, 1]&.to_i }.max || 0
      @spawn_count = [@spawn_count, taken].max
    end

    def remove_objects(keys, owner)
      keys.each { |key| remove(key) if owns?(owner, key) }
    end

    def owns?(owner, key) = @spawned[key] && @spawned[key][:owner] == owner

    def remove(key)
      @spawned.delete(key)[:object].destroy
    end

    # The game is gone: what this machine was moving stays, as its own; the rest leaves with the
    # others.
    def keep_only_my_objects(_peer)
      @despawned_away = []  # (no game to tell any more)
      @spawned.to_a.each do |key, entry|
        sync = entry[:object].get_component(NetworkSync)
        next remove(key) unless mine?(entry)

        entry[:owner] = LOCAL
        sync.owner = LOCAL
      end
    end

    # A newcomer is told the level the game plays, then (once it has it) what is spawned there.
    def greet(peer) = Level.welcome(peer)

    def send_spawned_to(peer)
      __deliver(SPAWNED, spawned_records, peer) if host?
    end

    # What a newcomer needs to see the objects spawned before it arrived, where they are now.
    def spawned_records
      @spawned.to_a.select { |_key, entry| entry[:object].alive? }.map { |key, entry| record_of(key, entry) }
    end

    # Someone got its place back after its connection dropped. The host shows it the objects as
    # they are now; the machine that was away catches up.
    def welcome_back(peer)
      return greet(peer) if host?

      catch_up_after_drop if peer == id
    end

    # Nothing this machine said while away went out: the others hear now which of its objects went
    # and which it made, and it starts the others' objects over from the host's list (it missed
    # what was spawned and removed meanwhile).
    def catch_up_after_drop
      tell_what_changed_away
      @spawned.to_a.each { |key, entry| remove(key) unless mine?(entry) }
    end

    def tell_what_changed_away
      # (Kept until the host's list comes: an object listed there that went meanwhile stays gone.)
      __deliver(DESPAWN, @despawned_away, :all) unless @despawned_away.empty?
      spawned_by(@my_id).each { |key, entry| __deliver(SPAWN, record_of(key, entry), :all) if entry[:object].alive? }
    end

    # Whether a spawned object is this machine's (as it was known in the game, even out of it now).
    def mine?(entry) = entry[:owner] == @my_id

    # One of this machine's objects went while it was reconnecting: the others hear once it is back.
    def note_despawned_away(key, owner)
      @despawned_away << key if reconnecting? && owner == @my_id
    end

    # A level loaded while reconnecting takes every object of this machine's with it.
    def note_scene_reset_away
      @despawned_away.concat(keys_spawned_by(@my_id)) if reconnecting?
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :check_authority, :refuse_spawn, :enter_game, :next_key, :spawned_by, :keys_spawned_by, :place,
            :spawned_body?, :record_of, :adopt_local_objects, :adopt, :remove_objects_of, :take_over_objects,
            :take_over_spawned, :count_past_old_host_keys, :remove_objects, :owns?, :remove, :keep_only_my_objects,
            :greet, :send_spawned_to, :spawned_records, :welcome_back, :catch_up_after_drop, :tell_what_changed_away,
            :mine?, :note_despawned_away, :note_scene_reset_away
  end
end
