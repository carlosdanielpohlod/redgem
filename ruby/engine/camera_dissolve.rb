module Camera
  # A cut that dissolves (Camera.cut_to with a dissolve): a behaviour of the camera cut to. The
  # first frame it updates in keeps its picture of the world; from the next frame on the game is
  # seen through the new camera, under that picture, which fades out over the dissolve. The old
  # view is held still as it fades (the renderer draws one camera a frame). It counts the game's
  # unscaled time, so it plays on while the game is paused, and it lies under the UI. A newer cut,
  # or Camera.main =, stops it at once.
  class Dissolve < Behaviour
    WHOLE = 1.0

    # Starts the dissolve over, `seconds` long. Returns it.
    def begin_dissolve(seconds)
      @seconds = seconds
      @elapsed = 0.0
      @held_at = nil
      @switched = false
      @playing = true
      self
    end

    def playing? = @playing && game_object.alive? && newest?

    # A dissolve never darkens the picture (a cut through black started during one starts from it).
    def darkness = 0.0

    def update(_dt)
      return unless playing?
      return hold unless @held_at
      return if Time.frame == @held_at # (the frame it keeps is drawn through the old camera)

      switch
      @elapsed += Time.unscaled_delta
      Camera.__show_held(held_alpha)
      @playing = share < WHOLE
    end

    private

    def newest? = Camera.__cut.equal?(self)

    # Keeps this frame's picture of the world, and shows it whole this frame.
    def hold
      Camera.__hold_picture
      @held_at = Time.frame
    end

    def switch
      return if @switched

      Camera.__choose(game_object, "Camera.cut_to")
      @switched = true
    end

    # How far through the dissolve it is, 0 to 1.
    def share = (@elapsed / @seconds).clamp(0.0, WHOLE)

    def held_alpha = ((WHOLE - share) * UI::OPAQUE).round
  end
end
