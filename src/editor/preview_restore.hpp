#pragma once

#include <cstdint>

namespace redgem {

// The edited scene's assets going back to the graphics card after a game replaced them (it loaded
// scenes or expanded prefabs): a share each frame, so the editor keeps drawing and answering while
// a big scene is sent again, instead of freezing on one long frame after Stop.
class PreviewRestore {
 public:
  // The game ended with the preview of `generation` to send again.
  void begin(std::uint64_t generation) {
    pending_ = true;
    generation_ = generation;
  }
  // The preview was sent whole some other way (a reload, another scene): nothing is left to do.
  void cancel() { pending_ = false; }
  bool pending() const { return pending_; }
  // Whether what was readied so far is of an older preview (it changed while it was sent): it is
  // dropped, and the preview of `generation` is readied from the start.
  bool restart_for(std::uint64_t generation) {
    const bool outdated = pending_ && generation != generation_;
    generation_ = generation;
    return outdated;
  }

 private:
  bool pending_ = false;
  std::uint64_t generation_ = 0;
};

}  // namespace redgem
