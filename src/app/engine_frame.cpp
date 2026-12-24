// Engine: one frame of a running game, in the order its parts run.

#include "app/engine.hpp"

#include <algorithm>
#include <string>

#include "app/scene_bodies.hpp"
#include "app/debug_labels.hpp"
#include "app/profile_overlay.hpp"
#include "app/scene_water.hpp"
#include "app/touch_circles.hpp"
#include "core/config.hpp"
#include "core/exit_codes.hpp"
#include "render/display_settings.hpp"
#include "scene/camera_ray.hpp"

namespace redgem {
namespace {

// Meters a second the ears may move and still be moving: faster is a cut or a teleport of the
// camera, which they do not hear as a rush through the world (the speed of sound itself).
constexpr float kFastestEars = 343.0f;

bool cut_away(Vec3 velocity) { return length(velocity) > kFastestEars; }

// Whether ears that were on camera `was` last frame moved with `camera`, over some time.
bool timed_on_camera(ObjectId was, ObjectId camera, float frame_seconds) {
  return was == camera && frame_seconds > 0.0f;
}

}  // namespace

bool Engine::finished() const { return context_.quit_requested || !presenter_->open(); }

// (Audio can query static bodies: it updates before the next physics step runs in parallel.)
void Engine::frame(float frame_seconds) {
  profiler_.begin_frame();
  prepare_frame();
  poll_network();
  answer_requests();
  follow_presenter();
  advance_and_send(frame_seconds);
  move_ears_with_camera(frame_seconds);
  audio().update(frame_seconds);
  begin_prepared_step();
  present();
  ++context_.time.frame;
  keep_bindings();
  switch_scene_if_asked();
  profiler_.finish_frame();
}

// The camera as the frame draws it (between its last two steps): what the player sees, and what the
// ears follow without lurching from step to step.
void Engine::move_ears_with_camera(float frame_seconds) {
  const ObjectId camera = scene_.main_camera();
  if (!context_.listener_follows_camera || camera == kNoObject) {
    ears_.reset();
    return;
  }
  const Transform world = drawn_transform(camera);
  // The ears are where the picture is taken from, its shake on it; how fast they go is the
  // camera's own travel, so a shake is not heard as a rush toward and away from every sound.
  const Transform seen = viewed_from(world, scene_.at(camera).camera_shake);
  AudioListener ears{seen.position, rotate(seen.rotation, Vec3::forward()), rotate(seen.rotation, Vec3::up()), {}};
  ears.velocity = ears_velocity(camera, world.position, frame_seconds);
  if (cut_away(ears.velocity)) ears.velocity = Vec3::zero();
  ears_ = EarsWere{camera, world.position};
  audio().set_listener(ears);
}

// How fast the ears go: by how far this camera went since last frame when they were on it, else still.
Vec3 Engine::ears_velocity(ObjectId camera, Vec3 now, float frame_seconds) const {
  if (!ears_.has_value()) return Vec3::zero();
  if (!timed_on_camera(ears_->camera, camera, frame_seconds)) return Vec3::zero();
  return (now - ears_->position) / frame_seconds;
}

// The frame's game (or loading), then what its scripts said goes out together: a write a machine.
void Engine::advance_and_send(float frame_seconds) {
  advance_or_loading(frame_seconds);
  network_.flush();
}

void Engine::prepare_frame() {
  const FrameProfileScope phase(profiler_, ProfilePhase::Input);
  read_input();
  hand_on_capture();
  context_.hud.clear();
  debug_draw_.clear();
  scripts_->vm().set_sampling(profiler_.enabled());
  start_scripts();
}

void Engine::start_scripts() {
  if (!frozen()) scripts_->start_pending();
}

void Engine::read_input() {
  input_source().show_touch_controls(context_.touch_controls);
  input_source().scale_touch_controls(held_ui_scale(context_.display.ui_scale));
  const SurfaceSize surface = presenter_->surface_size();
  input_source().fit_surface(static_cast<float>(surface.width), static_cast<float>(surface.height));
  // (The text fields of the frame before: this one draws its own.)
  input_source().request_text_input(context_.text_input);
  context_.text_input = {};
  input_.update(input_source());
  context_.keyboard_visible = input_source().soft_keyboard_shown();
}

void Engine::hand_on_capture() {
  if (const auto caught = input_.take_captured()) scripts_->dispatch(*caught);
}

InputSource& Engine::input_source() {
  if (options_.input != nullptr) return *options_.input;
  return scripted_input_;
}

void Engine::poll_network() {
  const FrameProfileScope phase(profiler_, ProfilePhase::Network);
  // On the real clock: the network does not pause with the game, nor hurry with its frames. A
  // long stall (a dragged window, a debugger) counts as one long frame, as it does for the game,
  // so that it does not run out the time the network gives its answers.
  const float lap = network_watch_.lap();
  const float seconds = std::min(lap, config::kMaxFrameSeconds);
  network_.forgive_stall(lap - seconds);  // (what the others sent while this one stood still)
  for (const net::NetworkEvent& event : network_.poll(seconds)) scripts_->dispatch(event);
  // Out of the game, nobody is waited for: the world is never left held (whatever the scripts did).
  if (network_.state() == net::NetworkSession::State::Offline) context_.level_held = false;
  // A game hosted on this machine's own port answers the neighbours looking for one.
  if (!found_by_neighbours()) discovery_.stop_announcing();
  discovery_.set_players(static_cast<int>(network_.peers().size()) + 1);
  discovery_.update(seconds);
}

void Engine::answer_requests() {
  const FrameProfileScope phase(profiler_, ProfilePhase::Http);
  for (const net::HttpResult& result : http_.poll()) scripts_->dispatch(result);
}

bool Engine::found_by_neighbours() const { return network_.hosting() && network_.room().empty(); }

bool Engine::captures_cursor() const { return context_.mouse_locked && !frozen(); }

void Engine::read_surface_sizes() {
  const SurfaceSize size = presenter_->surface_size();
  context_.screen_width = size.width;
  context_.screen_height = size.height;
  const SurfaceSize picture = presenter_->picture_size();
  context_.picture_width = picture.width;
  context_.picture_height = picture.height;
}

void Engine::follow_presenter() {
  read_surface_sizes();
  presenter_->capture_cursor(captures_cursor());
}

void Engine::advance_game(float frame_seconds) {
  // Time.scale slows or stops the simulation (0 pauses it); behaviours still get their update,
  // with a shorter delta, so menus work while the game is paused.
  const float scale = context_.time.scale;
  settle_physics();  // (where the step would have run in place: after the frame's start and its callbacks)
  run_fixed_steps(fixed_steps_due(frame_seconds, scale));
  const float unscaled = frame_length(frame_seconds);
  context_.time.unscaled_delta = unscaled;
  update_frame(unscaled * scale);
}

void Engine::run_fixed_steps(int steps) {
  const int in_place = overlaps_physics() ? std::max(steps - 1, 0) : steps;
  for (int i = 0; i < in_place; ++i) fixed_step(fixed_delta());
  if (in_place == steps) return;
  prepare_fixed_step(fixed_delta());
  step_prepared_ = true;
}

void Engine::begin_prepared_step() {
  if (!step_prepared_) return;
  overlapped_->begin_step(fixed_delta());
  step_prepared_ = false;
  step_in_flight_ = true;
}

void Engine::settle_physics() {
  if (!step_in_flight_) return;
  const FrameProfileScope phase(profiler_, ProfilePhase::Physics);
  step_in_flight_ = false;
  overlapped_->finish_step();
  finish_fixed_step(fixed_delta());
}

bool Engine::paced_by_clock() const { return !options_.fixed_step || context_.fixed_frame_seconds > 0.0f; }

float Engine::frame_length(float frame_seconds) const {
  // A long stall (a dragged window, a loading hitch) counts as one long frame, not as seconds of game.
  if (!options_.fixed_step) return std::min(frame_seconds, config::kMaxFrameSeconds);
  return context_.fixed_frame_seconds > 0.0f ? context_.fixed_frame_seconds : fixed_delta();
}

int Engine::fixed_steps_due(float frame_seconds, float scale) {
  if (paced_by_clock()) return clock_.advance(frame_length(frame_seconds) * scale);
  pending_steps_ += scale;
  const int steps = static_cast<int>(pending_steps_);
  pending_steps_ -= static_cast<float>(steps);
  return steps;
}

void Engine::update_frame(float delta) {
  context_.time.delta = delta;
  pose_by_clips(delta);
  particles_.update(delta);
  // (Animation events are part of the scripts' update: they come first in it.)
  hand_on_animation_events();
  scripts_->update(delta);
  process_destroyed();
  undo_bone_turns();
  if (delta > 0.0f) find_ground_for_feet(delta);
  turn_bones(delta);  // feet, heads and limbs, on top of the clips' pose and the scripts'
  snap_hitboxes();    // (the steps until the next frame meet them so posed)
  if (context_.renders_particles) particle_emitters_.advance(delta, scene_, particles_);
  record_lag();  // (where the frame shows them, all moved)
}

void Engine::pose_by_clips(float delta) {
  // Every animation of the scene plays in a loop unless a script said otherwise (Animation);
  // scripts run after and may override poses.
  undo_bone_turns();
  animations_.advance(delta, scene_);
  // Heads and limbs turned as the scripts last asked, on the clips' new pose (nothing eases): what
  // the scripts read, and their rays meet, is the pose the frame shows.
  turn_bones(0.0f);
  apply_root_motion();
  snap_hitboxes();
}

// They may share bones: the last turned is undone first.
void Engine::undo_bone_turns() {
  limb_reaches_.undo(scene_);
  head_aims_.undo(scene_);
  foot_plants_.undo(scene_);
}

void Engine::forget_bone_turns() {
  head_aims_.clear();
  limb_reaches_.clear();
  foot_plants_.clear();
}

void Engine::turn_bones(float delta) {
  foot_plants_.apply(scene_);  // (first: the hips carry all the rest)
  head_aims_.apply(scene_, delta);
  limb_reaches_.apply(scene_, delta);  // (hands and feet go where they reach, from a body so turned)
}

// Puts the scene as the frame draws it: bodies between their last two steps, and the limbs they
// carry placed again from there, so that a hand on a rail stays on it.
void Engine::place_as_drawn() {
  render_poses_.place(scene_, drawn_share());
  kept_rotations_ = limb_reaches_.rotations(scene_);
  kept_reaches_ = limb_reaches_;
  limb_reaches_.undo(scene_);
  limb_reaches_.apply(scene_, 0.0f);
}

// And back, to the bit: a script may be running, or the world be rewound.
void Engine::put_back_as_stepped() {
  for (const auto& [bone, rotation] : kept_rotations_) scene_.at(bone).local.rotation = rotation;
  limb_reaches_ = std::move(kept_reaches_);
  render_poses_.restore(scene_);
}

Transform Engine::drawn_transform(ObjectId id) {
  if (!limb_reaches_.carries(scene_, id)) return render_poses_.drawn(scene_, id, drawn_share());
  place_as_drawn();
  const Transform drawn = scene_.world_transform(id);
  put_back_as_stepped();
  return drawn;
}

// Where a bone is under its parent as its clips and scripts have it: without its look, its reach or
// the ground its feet found.
Transform Engine::local_in_pose(ObjectId bone) const {
  Transform local = scene_.at(bone).local;
  local.rotation = limb_reaches_.pose_behind(scene_, bone, local.rotation);
  local.rotation = head_aims_.pose_behind(scene_, bone, local.rotation);
  return foot_plants_.pose_behind(scene_, bone, local);
}

// Bones the physics turned in its step (a ragdoll's, a crate that looks at something): where it
// left them is their pose.
void Engine::take_driven_bones() {
  const auto driven = [this](ObjectId id) { return physics_->simulated_pose(id).has_value(); };
  head_aims_.forget_driven(scene_, driven);
  limb_reaches_.forget_driven(scene_, driven);
  foot_plants_.forget_driven(scene_, driven);
}

void Engine::apply_root_motion() {
  for (const RootMotion& motion : animations_.take_root_motion()) {
    const ObjectId object = scene_.resolve(motion.character);
    if (object != kNoObject) move_by(object, motion);
  }
}

namespace {

// Bodies the physics drives on its own, which root motion leaves to it.
bool simulated_on_its_own(BodyType type) { return type == BodyType::Dynamic || type == BodyType::Vehicle; }

}  // namespace

void Engine::move_by(ObjectId object, const RootMotion& motion) {
  if (simulated_on_its_own(physics_->body_type(object))) return;
  const Transform world = scene_.world_transform(object);
  scene_.set_world_rotation(object, normalize(quat_from_axis_angle(Vec3::up(), motion.yaw) * world.rotation));
  if (physics_->body_type(object) == BodyType::Character) {
    physics_->add_character_displacement(object, motion.translation);
  } else {
    scene_.set_world_position(object, world.position + motion.translation);
  }
}

void Engine::hand_on_animation_events() {
  for (const AnimationEvent& event : animations_.take_events()) scripts_->dispatch(event);
}

bool Engine::both_alive(const ContactEvent& event) const {
  return scene_.is_alive(event.self) && scene_.is_alive(event.other);
}

void Engine::fixed_step(float dt) {
  prepare_fixed_step(dt);
  const FrameProfileScope phase(profiler_, ProfilePhase::Physics);
  physics_->step(dt);
  finish_fixed_step(dt);
}

void Engine::prepare_fixed_step(float dt) {
  const FrameProfileScope phase(profiler_, ProfilePhase::Physics);
  context_.time.delta = dt;
  render_poses_.before_scripts(scene_, *physics_);
  scripts_->fixed_update(dt);
  process_destroyed();
  push_poses_and_float();
}

void Engine::finish_fixed_step(float dt) {
  context_.time.delta = dt;  // (the contacts' callbacks read the step's)
  render_poses_.begin_step(scene_, *physics_);
  bodies::pull_poses(scene_, *physics_);
  take_driven_bones();
  render_poses_.end_step(scene_);
  water_.set_wave_clock(context_.time.elapsed + static_cast<double>(dt));  // (where the step left the bodies)
  update_scene_water(water_, scene_, scene_desc_, *physics_, dt);
  for (const ContactEvent& event : physics_->drain_events()) {
    if (both_alive(event)) scripts_->dispatch(event);
  }
  process_destroyed();
  context_.time.elapsed += dt;
}

void Engine::push_poses_and_float() {
  find_water();  // primes newly spawned or teleported bodies
  bodies::push_poses(scene_, *physics_);
  apply_scene_buoyancy(water_, scene_, scene_desc_, *physics_, context_.time.elapsed);
}

void Engine::find_water() { update_scene_water(water_, scene_, scene_desc_, *physics_, 0.0f); }

void Engine::present() {
  const FrameProfileScope phase(profiler_, ProfilePhase::Presentation);
  // Drawn between their last two steps (labels and all), the bodies are back where the steps left
  // them before any script runs again.
  place_as_drawn();
  append_debug_labels(context_, debug_draw_);
  const std::string card_memory = shows_profile_stats(context_) ? presenter_->card_memory() : std::string();
  append_profile_overlay(context_, {presenter_->gpu_timings(), &scripts_->vm().sampler().profile(), card_memory});
  const TouchLayout* touch = input_source().touch_layout();
  controls_ = touch != nullptr ? control_circles(*touch) : std::vector<ControlCircle>();
  hand_to_presenter();
  put_back_as_stepped();
  forget_pictures_on_card();
}

void Engine::hand_to_presenter() {
  presenter_->present({scene_, scene_desc_, scene_generation_, context_.hud, particles_, context_.motion_blur,
                       context_.auto_exposure, controls_, images_dir_, context_.stop_recording_requested,
                       &water_.snapshot(), shows_profile_stats(context_), &debug_draw_, &water_.surfaces(),
                       &context_.material_emission, context_.backdrop_blur, &decals_, drawn_seconds()});
}

// The moment a frame shows: between the last two steps, as its bodies are.
double Engine::drawn_seconds() const {
  return context_.time.elapsed - static_cast<double>((1.0f - drawn_share()) * fixed_delta());
}

// A frame that took a whole step, or whose step is waiting for or on the physics thread (as its
// scripts run, then as it is drawn), draws the last step it has: the clock's share is of a step it
// does not have yet. (Each frame then stays about a step behind the clock.)
bool Engine::draws_last_step() const { return !paced_by_clock() || step_prepared_ || step_in_flight_; }

float Engine::drawn_share() const { return draws_last_step() ? 1.0f : std::clamp(clock_.alpha(), 0.0f, 1.0f); }

int Engine::run() {
  while (!finished()) frame(presenter_->frame_seconds());
  return kExitSuccess;
}

}  // namespace redgem
