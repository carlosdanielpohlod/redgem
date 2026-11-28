// Part of EditorSession: pose preview, an object shown posed by a clip in the Scene view while
// the game is stopped (see editor/pose_preview.hpp). The pose is laid on a copy of the preview
// scene: every edit reads the preview, which stays at rest, so no pose reaches the document.

#include "editor/editor_session.hpp"

namespace redgem {

std::vector<int> EditorSession::clips_moving(ObjectId id) const {
  return pose_preview::clips_moving(preview_desc(), id);
}

bool EditorSession::preview_pose(ObjectId id, int clip, float seconds) {
  const pose_preview::Pose pose{id, clip, seconds};
  if (!can_pose(pose)) return false;
  pose_ = pose;
  pose_marks_ = marks_of(pose);
  show_pose();
  return true;
}

bool EditorSession::can_pose(const pose_preview::Pose& pose) const {
  return editing() && pose.object == selection() && pose_preview::fits(preview_desc(), pose);
}

EditorSession::PoseMarks EditorSession::marks_of(const pose_preview::Pose& pose) const {
  return {preview_desc().nodes[static_cast<std::size_t>(pose.object)].stable_id,
          preview_desc().animations[static_cast<std::size_t>(pose.clip)].name};
}

bool EditorSession::pose_still_there(const pose_preview::Pose& pose) const {
  if (!pose_preview::fits(preview_desc(), pose)) return false;
  return marks_of(pose) == pose_marks_;
}

void EditorSession::end_pose_preview() {
  pose_.reset();
  posed_ = Scene{};  // (its memory goes)
}

void EditorSession::show_pose() {
  if (!editing()) return;
  if (!pose_.has_value()) return;
  const pose_preview::Pose pose = *pose_;
  // An edit renumbered the objects or the clips: the pose's object or clip is gone, or is another.
  if (!pose_still_there(pose)) return end_pose_preview();
  posed_ = preview_;
  pose_preview::show(preview_desc(), pose, posed_);
}

void EditorSession::keep_pose_with_selection() {
  if (pose_ && selection() != pose_->object) end_pose_preview();
}

}  // namespace redgem
