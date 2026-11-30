# A player's character the host moves (NetworkSync authority: :host) that its player's own machine
# moves at once anyway: it predicts the character from the player's input commands, and when the
# host's pose of it comes, puts it where the host had it and goes over the commands the host had not
# applied yet. A small difference is smoothed out over a moment; a large one is jumped over.
# The game says how to read a command and how a command moves the character. The same block runs
# on the host and on the player's machine, so both move it the same way:
#
#   hero.add_component(NetworkSync, owner: peer, key: "hero-#{peer}", authority: :host)
#   predicted = hero.add_component(PredictedCharacter)
#   predicted.read_input { { x: Input.axis(:horizontal), z: Input.axis(:vertical), jump: Input.pressed?(:jump) } }
#   predicted.move do |command, _dt|
#     { move: Vector3.new(command[:x], 0, command[:z]) * SPEED, jump: (JUMP_SPEED if command[:jump]) }
#   end
#
# The move block gives what the character does in one fixed step: move: (a horizontal velocity)
# and jump: (a speed, or nil). Alone, and on the host for its own player, it runs from the input
# with no network in between. The others see the character as NetworkSync shows it.
class PredictedCharacter < Behaviour
  SMOOTH_DISTANCE = 0.5        # meters: a difference up to this is smoothed out, a larger one jumped over
  SMOOTH_SECONDS = 0.1         # how long a difference takes to smooth out
  CORRECTION_TOLERANCE = 0.01  # meters: a smaller difference is none (poses travel to the millimeter)
  STILL = { move: Vector3.new(0, 0, 0), jump: nil }.freeze

  # How many times the host's pose said the character was elsewhere than predicted, and how many of
  # those it jumped there.
  attr_reader :corrections, :snaps

  def start
    @corrections = @snaps = 0
    @sent = []  # [[seq, command, velocity before it]...] the host had not applied, as of the newest pose
  end

  # The block that reads what the player asks for this fixed step: any message value.
  def read_input(&block) = (@read_input = block)

  # The block that says how a command moves the character in a fixed step of `dt` seconds:
  # { move: Vector3, jump: speed or nil }.
  def move(&block) = (@move = block)

  def fixed_update(dt)
    return unless ready?

    sync.moves? ? drive(dt) : predict(dt)
  end

  def sync = @sync ||= get_component(NetworkSync)

  private

  def ready? = @read_input && @move && sync

  # The host (or a machine alone) moves it from its owner's commands, its own player's included.
  def drive(dt)
    Network.input(@read_input.call) if sync.mine?
    _seq, command = Network.take_input(sync.__commander)
    @last_command = command if command
    step(@last_command, dt) if @last_command
  end

  # The owner's machine: puts it where the host says first, then moves it at once.
  def predict(dt)
    return unless sync.mine?

    sync.predicted = true
    reconcile(dt)
    smooth(dt)
    command = @read_input.call
    keep_sent(Network.input(command), command)
    step(command, dt)
  end

  # What was sent, with how fast the character went as it was: to start a replay from. Half a
  # second of it at most, as the host keeps (past that, the host had dropped the oldest anyway).
  def keep_sent(seq, command)
    return unless seq.is_a?(Integer)

    @sent << [seq, command, character.velocity]
    @sent.shift(@sent.size - most_sent) if @sent.size > most_sent
  end

  def most_sent = (Network::MAX_QUEUED_INPUT_SECONDS / Time.fixed_delta).ceil

  # Moves it in this fixed step, as the world's step will.
  def step(command, dt)
    move = steps_of(command, dt)
    character.move(move[:move])
    character.jump(move[:jump]) if move[:jump]
  end

  def steps_of(command, dt) = STILL.merge(@move.call(command, dt) || {})

  # A pose came from the host: back where it was then, and on through what it had not applied.
  def reconcile(dt)
    return unless new_pose?

    @poses_heard = sync.__poses_heard
    shown = transform.position
    replay(dt)
    settle(shown)
  end

  def new_pose? = sync.__latest_position && sync.__poses_heard != @poses_heard

  # (From the host's pose, at the speed the character went as the first command after it was made.)
  def replay(dt)
    acked = sync.acked_input
    @sent.reject! { |seq, _command, _velocity| seq <= acked }
    place(sync.__latest_position, @sent.first ? @sent.first[2] : character.velocity)
    @sent.each { |sent| replay_step(sent[1], dt) }
  end

  def replay_step(command, dt)
    move = steps_of(command, dt)
    character.simulate(dt, move: move[:move], jump: move[:jump])
  end

  # Where it was shown against where it should be: none, smoothed, or jumped over.
  def settle(shown)
    @correction = nil  # (what was left to smooth out was of a pose before)
    error = transform.position - shown
    return if error.length <= CORRECTION_TOLERANCE

    @corrections += 1
    return @snaps += 1 if error.length > SMOOTH_DISTANCE

    place(shown)
    @correction = error
    @correction_left = SMOOTH_SECONDS
  end

  # A part of the difference left goes in each fixed step, until it is all gone.
  def smooth(dt)
    return unless @correction

    part = @correction * [dt / @correction_left, 1.0].min
    place(transform.position + part)
    @correction -= part
    @correction_left -= dt
    @correction = nil if @correction_left <= 0.0
  end

  def place(position, velocity = character.velocity) = (character.state = { position: position, velocity: velocity })
end
