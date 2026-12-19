# Lets the object it is on (the player's hero) use what is near it. Every frame it picks the best
# Interactable in reach (Interaction.best_for), tells it when it gains and loses the focus, shows
# its prompt at the bottom of the screen with what the :interact action is bound to ("[E] Open
# the door", "[Y button] ..." with a gamepad), and uses it when the action is pressed or the
# prompt is tapped (or clicked). One with a hold_seconds is used only once the action (or the
# prompt) has been held that long: its prompt says "Hold [E] ..." over a bar that fills as it is
# held, letting go or losing the focus (out of reach, out of sight, disabled) starts it over, and
# a finished hold uses it once, however long the hold goes on, until it is let go.
#
#   find("Player").add_component(Interactor)
#
# Settings: pad (the player whose :interact it reads: 0 unless said), prompt (false draws no
# prompt: the game draws its own from `target` and `hold_progress`). While a menu is open
# (Time.scale = 0) it neither looks nor shows, and a hold waits with it, and while the player is
# in a conversation (and on the frame one ends: the press that ended it uses nothing) it has
# nothing in focus. On another machine's hero, and on a dedicated server, it does nothing.
class Interactor < Behaviour
  PROMPT_HEIGHT = 52      # pixels
  PROMPT_PADDING = 24     # pixels beside the prompt's text
  PROMPT_MARGIN = 96      # pixels from the bottom of the screen
  PROMPT_ANCHOR = :bottom
  HOLD_BAR_HEIGHT = 8     # pixels, over the prompt of a hold
  HOLD_BAR_GAP = 8        # pixels between the bar and the prompt

  # The Interactable in focus, or nil.
  attr_reader :target

  # Every Interactor of the scene whose object is still there: the players' heroes.
  def self.all = Interactor.registered.select { |interactor| interactor.game_object.alive? }

  def self.registered = @registered ||= []

  # The scene is gone, and its Interactors with it.
  def self.__forget_all = @registered = []

  def start = Interactor.registered << self

  def update(dt)
    return refocus(nil) unless looking?
    return if dt.zero?  # a menu is open: the focus, and a hold with it, waits for it to close

    refocus(Interaction.best_for(game_object))
    act(dt)
  end

  # How far a hold of what is in focus has got, from 0.0 to 1.0 (0.0 when nothing is being held,
  # and 1.0 while a finished hold is still held): for a game that draws its own prompt.
  def hold_progress
    return 0.0 unless @target && @hold_target.equal?(@target) && @target.hold_seconds.positive?

    (@hold_elapsed.to_f / @target.hold_seconds).clamp(0.0, 1.0)
  end

  # Uses what is in focus now (see Interaction.interact), a hold's time not waited out: a script
  # asking is not the player pressing. False when nothing is in focus.
  def use = @target ? Interaction.interact(game_object, @target) : false

  def on_destroy
    refocus(nil)
    Interactor.registered.delete(self)
  end

  def pad = prop(:pad, Input::FIRST_PAD)

  # What the prompt says for a target: "[E] Talk", "Hold [E] Talk" for one that is held to use, or
  # the target's text (held to use: after "Hold") alone when the action is bound to nothing.
  def prompt_label(target)
    binding = binding_shown
    text = target.prompt_text
    return hold_label(binding, text) if target.hold_seconds.positive?

    binding ? I18n.t("game.interaction.prompt", binding: binding, prompt: text) : text
  end

  private

  # Whether it picks a target now: this machine plays the object, and its player is not talking.
  def looking? = played? && !Dialogue.busy?

  # This machine plays the object: not another's hero, nor a dedicated server's stand-in.
  def played? = !Network.server? && get_component(NetworkSync)&.mine? != false

  def prompt? = prop(:prompt, true) != false

  def hold_label(binding, text)
    return I18n.t("game.interaction.hold", prompt: text) unless binding

    I18n.t("game.interaction.hold_prompt", binding: binding, prompt: text)
  end

  # A frame with the focus settled: the prompt is drawn, and what the player does with :interact
  # (or the prompt) is acted on.
  def act(dt)
    tapped, prompt_held = prompt_frame
    held = held?(prompt_held)
    release_hold unless held
    return cancel_hold unless @target

    @target.hold_seconds.positive? ? hold(dt, held) : press(tapped)
  end

  # The prompt drawn for the focus there is: whether it was tapped, and whether it is held down.
  # With nothing in focus, or no prompt asked for, neither.
  def prompt_frame = @target && prompt? ? draw_prompt : [false, false]

  # Whether :interact is held down now, by the action or by the prompt itself.
  def held?(prompt_held) = Input.action?(Interaction::ACTION, pad: pad) || prompt_held

  # A press (or a tap) on one that is not held to use.
  def press(tapped)
    cancel_hold
    use if tapped || Input.action_pressed?(Interaction::ACTION, pad: pad)
  end

  # A frame of holding the focus, or of not holding it: the time adds up while :interact (or the
  # prompt) is held, and the use comes once, when it reaches the target's hold_seconds. A hold
  # that finished waits to be let go before another can start, on this target or any other.
  def hold(dt, held)
    aim_hold
    return cancel_hold unless held
    return if @hold_spent

    @hold_elapsed = @hold_elapsed.to_f + dt
    finish_hold if @hold_elapsed >= @target.hold_seconds
  end

  # The hold is of the focus there is now: another focus starts its time over.
  def aim_hold
    return if @hold_target.equal?(@target)

    @hold_target = @target
    @hold_elapsed = 0.0
  end

  def finish_hold
    @hold_elapsed = @target.hold_seconds
    @hold_spent = true
    use
  end

  # A hold given up (let go, or the focus lost): its time is forgotten. A finished one stays
  # finished until the hold is let go (release_hold), so losing the focus does not arm it again.
  def cancel_hold
    @hold_target = nil
    @hold_elapsed = 0.0
  end

  # Nothing is held any more: a finished hold can be started again.
  def release_hold = @hold_spent = false

  def refocus(best)
    return if best.equal?(@target)

    Interaction.__blurred(game_object, @target) if still_there?(@target)
    @target = best
    cancel_hold
    Interaction.__focused(game_object, best) if best
  end

  # A target that was not destroyed meanwhile (a destroyed one hears nothing more).
  def still_there?(target) = !target.nil? && target.game_object.alive?

  # Draws the prompt, with a hold's bar over it; whether it was tapped (let go over it, as a
  # button is clicked), and whether it is held down now.
  def draw_prompt
    label = prompt_label(@target)
    width = UI.text_width(label, size: UI.label_size(PROMPT_HEIGHT)) + 2 * PROMPT_PADDING
    box = UI.placed(PROMPT_ANCHOR, 0, -PROMPT_MARGIN, width, PROMPT_HEIGHT)
    held = UI.button_state(box, false).pressed?
    tapped = UI.button(label, anchor: PROMPT_ANCHOR, x: 0, y: -PROMPT_MARGIN, width: width, height: PROMPT_HEIGHT)
    draw_hold_bar(box) if @target.hold_seconds.positive?
    [tapped, held]
  end

  # A hold's bar over its prompt: the track, and over it as much of it as the hold has got.
  def draw_hold_bar(box)
    bar = hold_bar(box)
    theme = UI.theme
    UI.rect(**bar, color: theme[:colors, :track], alpha: theme[:colors, :track_alpha], radius: HOLD_BAR_HEIGHT / 2)
    filled = (bar[:width] * hold_progress).to_i
    fill = bar.merge(width: filled)
    UI.rect(**fill, color: theme[:colors, :accent], radius: HOLD_BAR_HEIGHT / 2) if filled.positive?
  end

  # Where a hold's bar sits: over the prompt's box, as wide as it.
  def hold_bar(box)
    { x: box[:x], y: box[:y] - HOLD_BAR_GAP - HOLD_BAR_HEIGHT, width: box[:width], height: HOLD_BAR_HEIGHT }
  end

  # The name of the :interact binding the player would reach for: a gamepad's while one is
  # plugged in, a key's or the mouse's otherwise; nil when nothing is bound.
  def binding_shown
    bindings = Input.bindings(Interaction::ACTION, pad: pad)
    pad_first = Input.gamepad?(pad: pad)
    chosen = bindings.find { |binding| binding.start_with?(Input::PAD_PREFIX) == pad_first } || bindings.first
    chosen && GameMenu::BindingNames.of(chosen)
  end
end
