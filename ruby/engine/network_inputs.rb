# Input commands (experimental): what a player asked for in each fixed step, numbered, for the
# host to move that player's character by (the host decides where everyone is), while the
# player's own machine predicts it from the same commands:
#
#   def fixed_update(dt)                     # on the player's machine
#     Network.input({ move: [Input.axis(:horizontal), Input.axis(:vertical)], jump: Input.pressed?(:jump) })
#   end
#
#   def fixed_update(dt)                     # on the host, for each player
#     seq, command = Network.take_input(owner)
#     @last_command = command if command     # (none came this step: go on as before)
#     apply(@last_command, dt) if @last_command
#   end
#
#   Network.input_acked     # on the player's machine: the last of its commands the host applied
#   Network.pending_inputs  # [[seq, command]...] the host has not applied yet: to replay on its pose
#
# A command is any message value (see Network.emit), MAX_INPUT_BYTES long at most. The host keeps
# half a second of steps for each machine. When more than INPUT_CATCH_UP wait (they came in a
# burst), take_input skips the oldest, so that a player is never far behind. What it drops is in
# Network.input_stats. The host's own player goes through the same calls, with no network between.
module Network
  INPUT_SIZE = 2                   # [sequence number, command]
  MAX_QUEUED_INPUT_SECONDS = 0.5   # of steps the host keeps waiting for a machine, and a machine unacked
  INPUT_CATCH_UP = 3               # steps: with more waiting, take_input skips the oldest down to this many

  module Said
    class << self
      def input?(data) = list?(data, INPUT_SIZE) && sequence?(data[0])

      def sequence?(seq) = seq.is_a?(Integer) && seq.positive?
    end
  end

  class << self
    # Numbers a command and sends it to the host (or keeps it, on the host or alone); its number.
    def input(command)
      seq = (@input_seq || 0) + 1
      check_input_size([seq, command])
      @input_seq = seq
      keep_pending(seq, command)
      send_input(seq, command)
      seq
    end

    # On the host: the next command of machine `peer`, [seq, command], applied from now on (and
    # its machine told so); nil when none waits.
    def take_input(peer)
      queue = (@inputs || {})[peer]
      return nil if queue.nil? || queue.empty?

      catch_up(peer, queue)
      command = queue.shift
      passed(peer, command[0])
      (@applied_inputs ||= {})[peer] = command[0]
      acknowledge(peer, command[0])
      command
    end

    # On the host: the number of machine `peer`'s last command taken (0: none yet), for the poses
    # of what it drives for that player (NetworkSync authority: :host).
    def __applied_input(peer) = (@applied_inputs || {})[peer] || 0

    # The number of this machine's last command the host applied (0: none yet).
    def input_acked = @input_acked || 0

    # This machine's commands the host has not applied yet, oldest first: [[seq, command]...].
    def pending_inputs = (@pending_inputs || []).map(&:dup)

    private

    # The command with its number, as the host measures it.
    def check_input_size(data)
      return unless oversized_input?(data)

      raise ArgumentError, "an input command is #{__input_bytes(data)} bytes as it travels, with its number; " \
                           "at most #{MAX_INPUT_BYTES}"
    end

    def oversized_input?(data) = __input_bytes(data) > MAX_INPUT_BYTES

    # Steps of half a second at the game's tick: how many commands wait at most.
    def most_queued_inputs = (MAX_QUEUED_INPUT_SECONDS / Time.fixed_delta).ceil

    def keep_pending(seq, command)
      pending = (@pending_inputs ||= []) << [seq, command]
      pending.shift(pending.size - most_queued_inputs) if pending.size > most_queued_inputs
    end

    # To the host, or (on the host, or alone) kept for its own take_input. While reconnecting it is
    # not sent (it stays pending, to replay).
    def send_input(seq, command)
      return keep_input(id, seq, command) if host? || !__in_game?

      __deliver(INPUT, [seq, command], :host)
    end

    def receive_input(data, from)
      keep_received_input(from, data) if host? && from != HOST && Said.input?(data)
    end

    # (A host through a relay gets commands here unchecked: the engine refuses long ones on its own
    # host only.)
    def keep_received_input(peer, data)
      return dropped_inputs(oversized: 1) if oversized_input?(data)

      keep_input(peer, *data)
    end

    # Keeps a command of machine `peer` to be taken in its turn, in the order of its number: one that
    # comes after a newer one (the network delivered them out of order) still takes its place. A
    # repeat, one older than those already taken or skipped, or one half a second older than the
    # newest come, is dropped.
    def keep_input(peer, seq, command)
      queue = ((@inputs ||= {})[peer] ||= [])
      return dropped_inputs(old: 1) unless fresh_input?(peer, seq, queue)

      (@newest_input ||= {})[peer] = [newest_input(peer), seq].max
      in_order(queue, [seq, command])
      overflow(peer, queue)
    end

    def in_order(queue, input) = queue.insert(queue.index { |waiting, _| waiting > input[0] } || queue.size, input)

    # More than half a second waits: the oldest go.
    def overflow(peer, queue)
      past = queue.size - most_queued_inputs
      dropped_inputs(overflow: skip_inputs(peer, queue, past)) if past.positive?
    end

    def fresh_input?(peer, seq, queue) = in_window?(peer, seq) && queue.none? { |waiting, _| waiting == seq }

    def in_window?(peer, seq) = seq > input_floor(peer) && seq > newest_input(peer) - most_queued_inputs

    def newest_input(peer) = (@newest_input || {})[peer] || 0

    # The number of machine `peer`'s last command taken or skipped: none up to it is kept again.
    def input_floor(peer) = (@input_floor || {})[peer] || 0

    def passed(peer, seq) = (@input_floor ||= {})[peer] = [input_floor(peer), seq].max

    # Skips the `count` oldest waiting commands; how many.
    def skip_inputs(peer, queue, count)
      skipped = queue.shift(count)
      passed(peer, skipped.last[0])
      skipped.size
    end

    # Too many waiting (they came together): the oldest are skipped, down to INPUT_CATCH_UP.
    def catch_up(peer, queue)
      extra = queue.size - INPUT_CATCH_UP
      dropped_inputs(caught_up: skip_inputs(peer, queue, extra)) if extra.positive?
    end

    def dropped_inputs(old: 0, overflow: 0, caught_up: 0, oversized: 0)
      __inputs_dropped(old, overflow, caught_up, oversized)
    end

    def acknowledge(peer, seq)
      return applied(seq) if peer == id

      __deliver(INPUT_ACK, seq, peer)
    end

    def receive_input_ack(seq, from)
      applied(seq) if from == HOST && Said.sequence?(seq)
    end

    # The host applied this machine's command `seq`: it and those before it wait no more.
    def applied(seq)
      return if seq <= input_acked

      @input_acked = seq
      (@pending_inputs || []).reject! { |pending, _| pending <= seq }
    end

    # A game was entered or left: numbers start again.
    def forget_inputs(_peer)
      @input_seq = @input_acked = nil
      @pending_inputs = []
      @inputs = {}
      @input_floor = {}
      @newest_input = {}
      @applied_inputs = {}
    end

    def forget_inputs_of(peer)
      (@inputs || {}).delete(peer)
      (@input_floor || {}).delete(peer)
      (@newest_input || {}).delete(peer)
      (@applied_inputs || {}).delete(peer)
    end
    # (Named: mruby 4.1 makes a singleton method public whatever the
    # visibility above it says, so the ones meant private are said.)
    private :check_input_size, :oversized_input?, :most_queued_inputs, :keep_pending, :send_input, :receive_input,
            :keep_received_input, :keep_input, :in_order, :overflow, :fresh_input?, :in_window?, :newest_input,
            :input_floor, :passed, :skip_inputs, :catch_up, :dropped_inputs, :acknowledge, :receive_input_ack,
            :applied, :forget_inputs, :forget_inputs_of
  end
end
