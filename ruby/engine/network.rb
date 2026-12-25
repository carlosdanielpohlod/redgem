# Multiplayer: one machine hosts a game and the others join it, over the local network or the
# internet. Machines talk in named messages; each has an id (the host is 1).
#
#   Network.host                        # on one machine ...
#   Network.join("192.168.0.12")        # ... and on the others, by its address,
#   Network.search; Network.games       # or found by itself on the same network.
#
# Over the internet, where machines cannot reach each other directly, they meet on a relay:
#
#   Network.relay = "relay.example.com"
#   Network.host(room: true)            # Network.room is then a code like "K7QM3P" ...
#   Network.join(room: "K7QM3P")          # ... which is all the others need
#
# Or on a dedicated server (redgem-server), where the game runs with nobody at it and everyone joins:
#
#   Network.join("play.example.com")                  # any room with a free place
#   Network.join("play.example.com", room: "K7QM3P")  # the room a friend is in (their Network.room)
#   Network.server?                     # true on the server itself, which plays nobody
#   Network.players                     # the others who play: Network.peers without the server
#
# A join may carry what the game joined decides on (a session token from a login service), and
# that game decides who comes in (see network_approval.rb):
#
#   Network.join("play.example.com", auth: { token: token })
#   Network.authenticate { |peer, auth, decide| decide.accept(identity: ...) or decide.deny("why") }
#
# Every connection is encrypted (TLS). A join checks who answers by its fingerprint: a server's
# (what redgem-server and redgem-relay print, or game.json's "servers"), or a hosted game's code:
#
#   Network.join("play.example.com", fingerprint: "3F:A2:...:9C")
#   UI.text("Code: #{Network.host_code}", x: 20, y: 20)     # on the host ...
#   Network.join("192.168.0.12", fingerprint: "3FA2C-1B09E")  # ... and the code a player typed
#
#   Network.on(:hit) { |data, from| @health -= data[:damage] }
#   Network.emit(:hit, { damage: 3 })   # to everyone else; to: :host or to: a peer's id for one
#
# A message carries nil, true/false, numbers, texts, Vector3, and arrays and hashes of those.
# Messages arrive whole and in the order they were sent. What Network.on and the on_... calls
# register lasts until the next level is loaded. On a network game the host changes the level for
# everyone (Game.load_scene, see network_levels.rb).
#
# A player whose connection drops for a moment can get back in, with the same id, when the game
# hosting it says so (directly, on a dedicated server, or in a room on a relay, where the relay
# holds the places, the host's included):
#
#   Network.reconnect_window = 20           # on the host: seconds a dropped player's place is held
#   Network.on_reconnecting { |peer| ... }  # its connection dropped (on the host: someone's did)
#   Network.on_reconnected { |peer| ... }   # it is back in its place
#   Network.on_lost { |reason| ... }        # it could not get back in time: the game is gone
#
# In a room on a relay the game does not end with its host either: when the host leaves, or drops
# and does not come back within the window, the guest that has been there longest becomes the
# host, with the host's id, and the game goes on from the state every machine already holds
# (host migration). Network.host? says so on that machine; what only the old host knew (its
# scripts' own state, who it had let in) does not move, so a game that keeps such state sends it
# to everyone as it changes, or rebuilds it in the handler:
#
#   Network.on_host_change { |was| ... }    # was: the new host's id before it became the host
#
# In a big room every pose to every machine grows with the square of the room. The game hosting
# it (directly, in a room on a relay, or on a dedicated server) can say how far a machine is
# told of the others' objects, in meters from its own objects (game.json's
# network.interest_radius says it too):
#
#   Network.interest_radius = 60           # 0, the default: every pose to every machine
#
# A machine with no synced object of its own hears of everything, the host hears every pose
# itself, and Network.emit messages are never filtered.
module Network
  # (DEFAULT_PORT, DEFAULT_RELAY_PORT and DISCOVERY_PORT, the ports machines meet on; EVERYONE and
  # HOST, whom a message goes to; and MAX_PEERS, the machines one game holds, are the engine's:
  # see network_bindings.cpp.)
  LOCAL = 0   # the owner of something made while this machine was in no game
  MAX_SPAWNS_PER_PEER = 64   # objects one machine may have spawned at a time
  MAX_SPAWNS = 512           # ... and all of them together

  # What the engine's own messages are called. Games' names never start with "$".
  RESERVED = "$".freeze
  SYNC = "$sync".freeze          # where an object is: [key, position, rotation] (sent by __pose)
  SPAWN = "$spawn".freeze        # an object to create: [key, template, owner, position, rotation]
  SPAWNED = "$spawned".freeze    # the host to a newcomer: every object spawned so far
  DESPAWN = "$despawn".freeze    # objects that are gone: their keys
  CORRECT = "$correct".freeze    # from the host: where an object of ours is believed to be: [key, position]
  PLACE = "$place".freeze        # from the host: it put an object there (Network.teleport): [key, position]
  INTERACT = "$interact".freeze  # to the host: a client's hero uses something: [actor key, target key]
  LEVEL = "$level".freeze        # the host to everyone: [change, name] load that level (network_levels.rb)
  LEVEL_PLAYED = "$played".freeze  # the host to a newcomer: [change, name] the level the game plays
  LEVEL_READY = "$ready".freeze  # to the host: change, this machine has the level of that change
  LEVEL_GO = "$go".freeze        # the host to everyone (or a newcomer): change, everyone has it, play
  # Conversations and GameVariables (see network_dialogues.rb).
  TALK = "$talk".freeze            # host to a client: talk: [dialogue, actor key, speaker key or nil]
  STEP = "$step".freeze            # client to host: [dialogue, from node, choice index or nil, to node or nil]
  TALK_AT = "$talk_at".freeze      # host to a client: be at this node (nil: the end): [dialogue, node]
  TALK_LEFT = "$talk_left".freeze  # client to host: the player left the conversation: [dialogue]
  VARIABLE = "$variable".freeze    # host to everyone: [name, value]
  VARIABLES = "$variables".freeze  # host to a newcomer, or everyone: every variable, [[name, value]...]
  # Quests (see network_quests.rb).
  QUEST_REPORT = "$quest".freeze   # client to host: its player did this: [kind, subject, other or nil, count]
  # Input commands (see network_inputs.rb): INPUT, a machine to the host, [sequence number,
  # command], and INPUT_ACK, the host to a machine, the number of its last command applied, are
  # the engine's (see network_bindings.cpp).
  # Who answers each of them (see the methods of those names).
  ENGINE_MESSAGES = {
    SYNC => :receive_sync, SPAWN => :receive_spawn, SPAWNED => :receive_spawned, DESPAWN => :receive_despawn,
    LEVEL => :receive_level, LEVEL_PLAYED => :receive_level_played, LEVEL_READY => :receive_level_ready,
    LEVEL_GO => :receive_level_go, CORRECT => :receive_correction, PLACE => :receive_place,
    INTERACT => :receive_interact, TALK => :receive_talk, STEP => :receive_step, TALK_AT => :receive_talk_at,
    TALK_LEFT => :receive_talk_left,
    VARIABLE => :receive_variable, VARIABLES => :receive_variables, QUEST_REPORT => :receive_quest_report,
    INPUT => :receive_input, INPUT_ACK => :receive_input_ack
  }.freeze
  # What the engine does about what happens on the network, before the game hears of it.
  REACTIONS = {
    connected: %i[forget_view_time forget_inputs enter_game], joined: %i[greet tell_variables],
    left: %i[remove_objects_of], reconnected: %i[welcome_back tell_variables],
    host_changed: %i[take_over_objects],
    disconnected: %i[forget_view_time forget_inputs keep_only_my_objects],
    lost: %i[forget_view_time forget_inputs keep_only_my_objects]
  }.freeze
  # ... and after it (the game's handlers may still ask who was there).
  AFTERWARDS = {
    left: %i[forget_peer forget_talks_of forget_inputs_of], disconnected: %i[forget_game forget_all_talks],
    lost: %i[forget_game forget_all_talks]
  }.freeze
  # The events whose handlers get why, instead of a peer.
  REASONED = %i[failed disconnected lost].freeze

  # (WAITING_PER_ADDRESS and MOST_WAITING_PER_ADDRESS, how many machines from one address may wait
  # to be let in at once unless the game says and at most, are the engine's: see network_bindings.cpp.)
  @handlers = {}
  @listeners = {}

  class << self
    # Where machines meet over the internet: "relay.example.com", or "relay.example.com:9000".
    # Anyone can run one with `redgem-relay`.
    attr_accessor :relay

    # The port games look for each other on. Every copy of a game must use the same one; another
    # game may pick its own to keep to itself.
    attr_writer :discovery_port

    def discovery_port = @discovery_port || DISCOVERY_PORT

    # Starts looking for games hosted on this network; Network.games lists them as they answer.
    def search = __search(discovery_port)

    # Starts a game others can join (leaving the one this machine is in). False when it could not.
    # Machines on the same network find it by themselves, under `name` (the game's title unless
    # said), unless visible: false. With room: true the game is a room on the relay instead:
    # on_connect follows, and Network.room is then the code the others join with.
    # waiting_per_address: how many machines behind one address (players sharing a network that
    # reaches the internet through one address) may be joining at the same moment.
    # Every connection is encrypted. A game hosted here proves itself with an identity made for
    # it: Network.host_code is what to show the players who join, Network.fingerprint the whole of
    # it. fingerprint: (with room: true) is the relay's, as with join.
    def host(port: DEFAULT_PORT, name: nil, visible: true, room: false, waiting_per_address: WAITING_PER_ADDRESS,
             fingerprint: nil)
      # (A number or a fingerprint it does not take raises before the game this machine is in is left.)
      waiting = __waiting_per_address(waiting_per_address.to_i)
      pin = relay_pin(fingerprint, room)
      leave
      return __host_room(*relay_address, pin) if room

      __host(port.to_i, name.to_s, visible, discovery_port, waiting)
    end

    # Starts joining a game (leaving the one this machine is in): at an address, or with
    # room: "K7QM3P" on the relay (or, with an address too, on the dedicated server there).
    # auth: (a hash) goes with it, for the game joined to decide on (Network.authenticate).
    # fingerprint: is who must answer: a relay's or a dedicated server's whole fingerprint, or the
    # code a player's hosted game shows (Network.host_code). Without it, game.json's "servers"
    # say, and for an address they do not name the connection is encrypted but who answers is
    # not checked. A machine that is not the one expected fails the join, saying so.
    # on_connect or on_fail tells how it went, a moment later.
    def join(address = nil, port: DEFAULT_PORT, room: nil, auth: nil, fingerprint: nil)
      # (Raises before this machine's game is left. A room's is a relay's or a server's: whole.)
      pin = fingerprint && __pin(fingerprint.to_s, !room.nil?)
      leave
      return join_room(address, port, room, auth, pin) if room
      raise ArgumentError, "join needs an address or a room" if address.nil?

      __join(address.to_s, port.to_i, auth, pin)
    end

    def leave
      was_in_game = __in_game?
      __leave
      __event(:disconnected, 0, "", nil) if was_in_game
    end

    # Sends a message. False when it could not be sent (offline, or nobody with that id).
    def emit(name, data = nil, to: :all)
      name = name.to_s
      raise ArgumentError, "message names starting with #{RESERVED} are the engine's" if name.start_with?(RESERVED)

      __deliver(name, data, to)
    end

    # Runs the block with a message's data, the id of who sent it and, on the host, the time the
    # sender showed the others at when it sent it (its view time; nil from the host itself or
    # offline): a shot judged there is traced in Physics.rewind(view_time) { ... }.
    def on(name, &block) = (@handlers[name.to_s] ||= []) << block

    # The time on the host's clock (Network.time) this machine shows the others' objects at: a
    # moment behind the host, since their poses come through it and are shown a little behind the
    # newest (NetworkSync). Every message a guest sends carries it, for the host to judge a shot
    # by what the shooter saw. On the host, and out of a game, the network's time now; on a guest
    # nil until it shows an object the host passed on.
    def view_time = host? || !online? ? time : @view_time

    # A watched object was shown at host time `at` this frame. Of those this frame, the newest
    # counts: one whose poses stopped coming holds an old time.
    def __shown_at(at)
      @view_time = at if newer_view?(at)
      @view_frame = Time.frame
      self.__view_time = @view_time unless host?
    end

    def on_connect(&block) = listen(:connected, block)        # this machine is in the game
    def on_fail(&block) = listen(:failed, block)              # |reason| the join did not work out (reason may be nil)
    def on_disconnect(&block) = listen(:disconnected, block)  # |reason| the game is gone (why, when said)
    def on_join(&block) = listen(:joined, block)              # |peer| someone arrived
    def on_leave(&block) = listen(:left, block)               # |peer, why| someone left (on the host: why it let it go)
    def on_reconnecting(&block) = listen(:reconnecting, block) # |peer| a connection dropped: the place is held
    def on_reconnected(&block) = listen(:reconnected, block)   # |peer| it is back in its place, with its id
    def on_lost(&block) = listen(:lost, block)                 # |reason| this machine could not get back in
    def on_host_change(&block) = listen(:host_changed, block)  # |was| a new host was elected (was: its old id)

    # Called by the engine for everything that happens on the network. `detail`: a message's time
    # on the host's clock (see receive), or an approval's ticket.
    def __event(kind, peer, name, data, detail = nil)
      return receive(name, data, peer, detail) if kind == :message
      return consider(peer, data, detail.to_i) if kind == :approval

      happened(kind, peer, name)
    end

    # Called by the engine when a level is loaded: its objects and handlers are gone, and so are the
    # objects spawned in it, on every machine (all of them change level together).
    def __scene_reset
      Level.arrived
      note_scene_reset_away
      @handlers = {}
      @listeners = {}
      @synced = {}
      @spawned = {}
    end

    # Whether this machine is in a game: online, or reconnecting to it (its place and id are held,
    # and the others' objects are still theirs).
    def __in_game? = online? || reconnecting?

    # Sends any message, the engine's own included (emit is the one for games). What is said about
    # the objects of the next level waits until every machine has it (Level.holds?).
    def __deliver(name, data, to)
      return Level.hold_back(name, data, to) if Level.holds?(name)

      __emit(name, data, { all: EVERYONE, host: HOST }.fetch(to) { to.to_i })
    end

    private

    def listen(kind, block) = (@listeners[kind] ||= []) << block

    # Whether `at` is this frame's first view time, or newer than the one before.
    def newer_view?(at) = @view_frame != Time.frame || @view_time.nil? || at > @view_time

    # A game was entered or left: the view time was of another host's clock.
    def forget_view_time(_peer)
      @view_time = nil
      self.__view_time = nil
    end

    # Someone came, went, or the game started or ended: the engine reacts, then the game's handlers
    # hear of it (a failed join's with its reason, when there is one).
    def happened(kind, peer, name)
      react(REACTIONS, kind, peer)
      told = told_for(kind, peer, name)
      (@listeners[kind] || []).dup.each { |block| block.call(*told.first(arguments_for(block, told))) }
      react(AFTERWARDS, kind, peer)
    end

    def react(reactions, kind, peer) = reactions.fetch(kind, []).each { |reaction| __send__(reaction, peer) }

    # What every handler of an event may take: what told_about says, then, for a player who left,
    # why the host let it go.
    def told_for(kind, peer, name)
      told = [told_about(kind, peer, name)]
      told << (name.to_s.empty? ? nil : name) if kind == :left
      told
    end

    # How many of what an event tells a handler takes: a lambda or a method that takes the peer
    # alone gets the peer alone.
    def arguments_for(block, told) = block.arity.between?(1, told.size) ? block.arity : told.size

    # What the handlers of an event get: the peer, or why a join failed, the game ended for this
    # machine, or it could not get back in (nil when nobody said).
    def told_about(kind, peer, name)
      return peer unless REASONED.include?(kind)

      name.to_s.empty? ? nil : name
    end

    # The relay's whole fingerprint a host pins it by, as the natives take it; nil without one. (A
    # game hosted at this machine's own address is checked by no one: it has nothing to pin.)
    def relay_pin(fingerprint, room)
      return nil if fingerprint.nil?
      raise ArgumentError, "fingerprint: is the relay's: it goes with room: true" unless room

      __pin(fingerprint.to_s, true)
    end

    # A room by its code: on the dedicated server at `address` when there is one, on the relay otherwise.
    def join_room(address, port, room, auth, pin)
      server = address.nil? ? relay_address : [address.to_s, port.to_i]
      __join_room(*server, room.to_s.strip.upcase, auth, pin)
    end

    # The relay as [address, port].
    def relay_address
      raise ArgumentError, "say where the relay is first: Network.relay = \"relay.example.com\"" if relay.to_s.empty?

      address, port = relay.to_s.split(":")
      [address, (port || DEFAULT_RELAY_PORT).to_i]
    end

    # A message came: one of the engine's own, or one for the game's handlers.
    # (What is said about objects between two levels is of a level this machine does not have.)
    # `time`: for a pose, when the host passed it on; for a guest's message heard on the host, the
    # time the guest showed the others at as it sent it (its view time, for Physics.rewind).
    def receive(name, data, from, time = nil)
      return if Level.holds?(name)
      return receive_engine_message(name, data, from, time) if ENGINE_MESSAGES.key?(name)

      (@handlers[name] || []).dup.each { |block| hand_to(block, data, from, time) }
    end

    # One of the engine's own messages: a pose takes its time too.
    def receive_engine_message(name, data, from, time)
      return receive_sync(data, from, time) if name == SYNC

      __send__(ENGINE_MESSAGES[name], data, from)
    end

    # A handler gets what was sent, who sent it and its view time, as many of them as it takes.
    def hand_to(block, data, from, time)
      given = [data, from, time]
      block.call(*given.first(arguments_taken(block, given.size)))
    end

    # How many arguments a handler takes, at most `most`: a block takes them all, a lambda or a
    # method its parameters (any number with a rest one).
    def arguments_taken(block, most)
      return most unless block.lambda?

      kinds = block.parameters.map(&:first)
      return most if kinds.include?(:rest)

      [kinds.count { |kind| %i[req opt].include?(kind) }, most].min
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :listen, :newer_view?, :forget_view_time, :happened, :react, :told_for, :arguments_for, :told_about,
            :relay_pin, :join_room, :relay_address, :receive, :receive_engine_message, :hand_to, :arguments_taken
  end
end
