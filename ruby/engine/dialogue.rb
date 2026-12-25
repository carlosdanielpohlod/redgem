# Conversations with the people of a game, written in dialogue files: dialogues/<name>.json, each a
# set of lines (nodes) that lead to one another, some with choices for the player. Their texts are
# I18n keys, whose {placeholders} show GameVariables or the game's own placeholder source (see
# Dialogue.placeholder_source); conditions and effects read and change GameVariables and quest
# stages:
#
#   {
#     "start": "hello",
#     "nodes": {
#       "hello": { "speaker": "baker.name", "text": "baker.hello", "voice": "baker/hello",
#                  "choices": [
#                    { "text": "baker.buy", "if": [{ "var": "gold", "at_least": 5 }],
#                      "effects": [{ "add": "gold", "by": -5 }, { "set": "has_bread", "to": true }],
#                      "next": "thanks" },
#                    { "text": "baker.bye", "end": true } ] },
#       "thanks": { "text": "baker.thanks", "effects": [{ "quest": "bread", "to": "done" }], "end": true }
#     }
#   }
#
# A node has a "text", maybe a "speaker" (the key of the name shown) and a "voice" (a sound in
# sounds/, named as Audio.play names it: it plays from the speaker's head, and the line goes on as it
# ends; see Dialogue::Voice), and goes on in one way: "next" (a node, or a list of branches, the
# first whose "if" holds: [{ "if": [...], "next": "a" }, { "next": "b" }]), "choices", or
# "end": true. "start" goes as "next" does. Its "effects" happen as it is reached; a choice's, as it
# is chosen. A condition reads a { "var": name } or a { "quest": name } and holds when the value
# "is", is "not", is "at_least" or "at_most" something. An effect does { "set": name, "to": value },
# { "add": name, "by": number }, { "quest": name, "to": stage }, or { "event": name, "data": value },
# which Dialogue.on(:event) hears of. `redgem check` reads every dialogue file (see
# docs/scripting/dialogue.md).
#
# A conversation starts from on_interact (see Talkable, which does it), on the host in a game over
# the network: Dialogue.start runs it on the machine of the player whose hero it is, as that
# player's own. Its effects happen on the host, where it is followed step by step: a client cannot
# say it chose what it was not offered.
module Dialogue
  EVENTS = %i[start line end event].freeze
  PLACEHOLDER_START = "{".freeze
  PLACEHOLDER_END = "}".freeze
  @handlers = {}
  @scripts = {}
  @mirrors = {}   # on the host: the conversations of the other players, by their machine's id
  @placeholder_source = nil

  class << self
    # What reads and changes quest stages: an object with stage(name) and set_stage(name, stage,
    # conversation). Quests (see quests.rb) unless a game says.
    attr_writer :quests

    def quests = @quests || Quests

    # The conversation this machine's player is in, or nil.
    attr_reader :current

    # The dialogue of that name, read from its file once. Raises for one that is not there or does
    # not read (saying where).
    def load(name) = @scripts[name.to_s] ||= Script.new(name.to_s, __read(name.to_s))

    # Starts a conversation of `actor` (the hero of a player) with `speaker` (who talks to it), on
    # the machine of that player (ending the one it was in). The conversation, or true when it went
    # to another machine. Raises on a client: the host starts them (from on_interact).
    def start(name, actor:, speaker: nil)
      raise ArgumentError, "Dialogue.start runs on the host in a game over the network" if client?

      script = name.is_a?(Script) ? name : load(name)
      peer = player_of(actor)
      return Network.__talk(peer, script, actor, speaker) if peer

      __here(script, actor, speaker, deciding: true)
    end

    # Whether this machine's player is in a conversation, or left one this frame: the press that
    # ended it is not also a use of what is in front of the hero (see Interactor).
    def busy? = !@current.nil? || @ended_frame == Time.frame

    # Ends the conversation this machine's player is in.
    def stop = @current&.stop

    # Called by the engine every frame: the line of this machine's player's conversation goes on
    # as its voice clip ends.
    def __update(_dt) = @current&.__update

    # :start, :line and :end |conversation| (this machine's player's), and :event |name, data,
    # conversation| (where effects happen: the host).
    def on(event, &block)
      raise ArgumentError, "Dialogue.on takes #{EVENTS.inspect}, not #{event.inspect}" unless EVENTS.include?(event)

      (@handlers[event] ||= []) << block
    end

    # The game's own source of {placeholder} values, for the names GameVariables has no value for:
    # a Hash by name (String or Symbol keys, read as the text is shown, so changing it changes
    # what shows), something callable with a placeholder's name (a String) answering its value, or
    # nil for none:
    #
    #   Dialogue.placeholder_source = { hero: "Ana" }   # "Hello, {hero}" shows "Hello, Ana"
    #
    # A nil value is no value: the placeholder shows as written. The source is this machine's own
    # (over the network each machine fills from its source, where GameVariables are the shared
    # ones), and it lasts until the next level is loaded, as what Dialogue.on registers.
    attr_reader :placeholder_source

    def placeholder_source=(source)
      unless source.nil? || source.is_a?(Hash) || source.respond_to?(:call)
        raise ArgumentError, "Dialogue.placeholder_source is a Hash, something callable with a " \
                             "placeholder's name, or nil, not #{source.inspect}"
      end

      @placeholder_source = source
    end

    # What a line's {placeholders} can be filled from, by name ("Bread costs {price}" with
    # GameVariables[:price] = 5 shows "Bread costs 5"): every GameVariable, and a Hash placeholder
    # source's values for the names GameVariables has none for. (A callable source is asked by
    # name as a text is shown, so its values are not here.)
    def placeholders
      values = {}
      source_placeholders(values) if @placeholder_source.is_a?(Hash)
      GameVariables.to_h.each { |name, value| values[name.to_sym] = value }
      values
    end

    # The text of a line's, a speaker's or a choice's I18n key, its {placeholders} filled: from
    # GameVariables, and for a name they have no value for, from the placeholder source. (Only the
    # names the text asks for are looked up: a box reads it every frame.)
    def shown(key)
      text = I18n.t(key)
      return text unless text.include?(PLACEHOLDER_START)

      values = placeholder_values(text)
      values.empty? ? text : I18n.t(key, **values)
    end

    # This machine's player's last conversation, or nil.
    def __last = @last

    # Puts this machine's player's conversation where the host says (nil: the end), even one that
    # had ended here.
    def __resume(conversation, node_id)
      @current = conversation unless node_id.nil?
      conversation.__jump(node_id)
    end

    # The host's copy of another player's conversation, or nil.
    def __mirror_of(peer) = @mirrors[peer]

    # Starts this machine's player's conversation. deciding: its effects happen here.
    def __here(script, actor, speaker, deciding:, &stepped)
      @current&.stop(quietly: true)
      @current = @last = Conversation.new(script, actor: actor, speaker: speaker, deciding: deciding, shown: true,
                                          &stepped)
      tell(:start, @current)
      @current.begin
    end

    # The host follows another player's conversation, to make its effects happen.
    def __follow(peer, script, actor, speaker)
      @mirrors[peer] = Conversation.new(script, actor: actor, speaker: speaker, deciding: true, shown: false)
      @mirrors[peer].begin
    end

    def __forget(peer) = @mirrors.delete(peer)

    # The game over the network is gone: the other players' conversations, and this one's if it
    # was another machine's to decide.
    def __network_gone
      @mirrors = {}
      @current&.stop(quietly: true) unless @current&.deciding?
      @last = nil
    end

    # Called by a conversation as it moves on and ends.
    def __shown(event, conversation)
      ended(conversation) if event == :end && @current.equal?(conversation)
      tell(event, conversation)
    end

    def __event(name, data, conversation) = tell(:event, name, data, conversation)

    # Called by the engine when a level is loaded: every conversation ends with it.
    def __scene_reset
      @current&.stop(quietly: true)
      @last = nil
      @handlers = {}
      @scripts = {}
      @mirrors = {}
      @placeholder_source = nil
    end

    private

    # A Hash placeholder source's values into `values`, by name, for the names it has one for.
    def source_placeholders(values)
      @placeholder_source.each_key { |name| source_placeholder(values, name) }
    end

    def source_placeholder(values, name)
      return unless name.is_a?(String) || name.is_a?(Symbol)

      value = source_value(name.to_s)
      values[name.to_sym] = value unless value.nil? || name.to_s.empty?
    end

    # The values of the {placeholders} a text asks for, by name: the ones that have a value.
    def placeholder_values(text)
      values = {}
      placeholder_names(text).each do |name|
        value = placeholder_value(name)
        values[name.to_sym] = value unless value.nil?
      end
      values
    end

    # A placeholder's value: its GameVariable, else the placeholder source's, else nil.
    def placeholder_value(name)
      value = GameVariables[name] if GameVariables.name?(name)
      value.nil? ? source_value(name) : value
    end

    # The placeholder source's value for a name, or nil when it has none (or there is none).
    def source_value(name)
      case @placeholder_source
      when Hash then hash_value(name)
      when nil then nil
      else @placeholder_source.call(name)
      end
    end

    # A Hash placeholder source's value for a name: its String key, else its Symbol key.
    def hash_value(name)
      return @placeholder_source[name] if @placeholder_source.key?(name)

      symbol = name.to_sym
      @placeholder_source[symbol] if @placeholder_source.key?(symbol)
    end

    # The names a text's {placeholders} ask for, each once, read as they are filled (see
    # fill_placeholders in src/core/text_placeholders.cpp): from a "{" to the next "}".
    def placeholder_names(text)
      names = []
      from = 0
      while (start = text.index(PLACEHOLDER_START, from)) && (finish = text.index(PLACEHOLDER_END, start))
        name = text[(start + 1)...finish]
        names << name unless name.empty? || names.include?(name)
        from = finish + 1
      end
      names
    end

    def ended(conversation)
      @current = nil
      @ended_frame = Time.frame
      conversation
    end

    def tell(event, *values) = (@handlers[event] || []).dup.each { |block| block.call(*values) }

    def client? = Network.online? && !Network.host?

    # The machine whose player plays the actor, when it is another one.
    def player_of(actor)
      sync = actor&.get_component(NetworkSync)
      return nil if sync.nil? || !Network.online? || sync.mine?

      sync.owner
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :source_placeholders, :source_placeholder, :placeholder_values, :placeholder_value, :source_value,
            :hash_value, :placeholder_names, :ended, :tell, :client?, :player_of
  end
end
