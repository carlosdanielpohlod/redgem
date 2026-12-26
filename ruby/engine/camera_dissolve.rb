module Camera
  # A cut that dissolves (Camera.cut_to with a dissolve): a behaviour of the camera cut to. The
  # first frame it updates in keeps its picture of the world; from the next frame on the game is
  # seen through the new camera, under that picture, which fades out over the dissolve. The old
  # view is held still as it fades (the renderer draws one camera a frame). It counts the game's
  # unscaled time, so it plays on while the game is paused, and it lies under the UI. A newer cut,
  # or Camera.main =, stops it at once. Started during another cut, the picture it keeps is what
  # that cut showed: as dark, and with the view another dissolve or wipe held, as faded or wiped.
  class Dissolve < Behaviour
    WHOLE = 1.0

    # A picture a cut shows of one kept: how opaque (0 to 255), the frame it was kept in, and how
    # much of its width a wipe has taken from the left (0 to 1; none for a dissolve).
    Held = Struct.new(:alpha, :frame, :wiped)
    NOTHING_HELD = Held.new(0, 0, 0.0).freeze

    # How dark the picture is before it is kept (it is kept dark: none after).
    attr_reader :darkness

    # Starts the dissolve over, `seconds` long, from a picture that dark and with that held picture
    # over it (a cut it takes over from). Returns it.
    def begin_dissolve(seconds, darkness = 0.0, held = NOTHING_HELD)
      @seconds = seconds
      @elapsed = 0.0
      @darkness = darkness
      @held_before = held
      restart
    end

    def playing? = @playing && game_object.alive? && newest?

    # The held picture it shows now (what a cut taking over goes on fading out).
    def held = @held_at ? Held.new(held_alpha, @held_at, wiped) : @held_before

    def update(_dt)
      return unless playing?
      return hold unless @held_at
      return if Time.frame == @held_at # (the frame it keeps is drawn through the old camera)

      switch
      @elapsed += Time.unscaled_delta
      Camera.__show_held(held_alpha, @held_at, wiped)
      @playing = share < WHOLE
    end

    private

    def restart
      @held_at = nil
      @switched = false
      @playing = true
      self
    end

    def newest? = Camera.__cut.equal?(self)

    # Keeps this frame's picture of the world, as the cut taken over left it, and shows it whole.
    def hold
      Camera.__hold_picture
      show_before
      @held_at = Time.frame
      @darkness = 0.0
    end

    # What the cut taken over showed, drawn before the hold (each is put under all drawn so far: the
    # held picture under the darkness).
    def show_before
      alpha = (@darkness * UI::OPAQUE).round
      Camera.__darken(alpha) if alpha.positive?
      Camera.__show_held(@held_before.alpha, @held_before.frame, @held_before.wiped) if @held_before.alpha.positive?
    end

    def switch
      return if @switched

      Camera.__choose(game_object, "Camera.cut_to")
      @switched = true
    end

    # How far through the dissolve it is, 0 to 1.
    def share = (@elapsed / @seconds).clamp(0.0, WHOLE)

    def held_alpha = ((WHOLE - share) * UI::OPAQUE).round

    # How much of the held picture's width is gone from the left: none, it fades whole (a wipe
    # takes it away instead: Camera::Wipe).
    def wiped = 0.0
  end
end
