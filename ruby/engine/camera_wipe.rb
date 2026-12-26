module Camera
  # A cut that wipes (Camera.cut_to with a wipe): like a dissolve (Camera::Dissolve), the first
  # frame it updates in keeps its picture of the world and from the next frame on the game is seen
  # through the new camera under that picture, but the picture does not fade: an edge crosses it
  # from the left over the wipe's seconds, the new view showing where the edge has passed and the
  # old view, held still, where it has not. It counts the game's unscaled time, so it plays on
  # while the game is paused, and it lies under the UI. A newer cut, or Camera.main =, stops it at
  # once; a cut taking over from it goes on from the picture as wiped as it was.
  class Wipe < Dissolve
    # Starts the wipe over, `seconds` long, from a picture that dark and with that held picture
    # over it (a cut it takes over from). Returns it.
    def begin_wipe(seconds, darkness = 0.0, held = NOTHING_HELD)
      begin_dissolve(seconds, darkness, held)
    end

    private

    # The held picture stays whole where the edge has not reached: it is taken away, not faded.
    def held_alpha = UI::OPAQUE

    # How much of the held picture's width the edge has taken from the left, 0 to 1.
    def wiped = share
  end
end
