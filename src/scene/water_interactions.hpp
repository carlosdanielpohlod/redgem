#pragma once

#include <vector>

#include "scene/water_geometry.hpp"
#include "scene/water_ripples.hpp"

namespace redgem {

inline constexpr std::size_t kMaxWaterBodies = 256;     // sampled moving bodies, in scene order
inline constexpr std::size_t kMaxWaterContacts = 1024;  // retained body/surface pairs
inline constexpr float kWaterContactSkin = 0.025f;      // meters of hysteresis around the undisplaced plane
inline constexpr float kWaterImpulseCooldown = 0.12f;   // simulation seconds between a pair's impulses
inline constexpr float kWaterWakeDistance = 0.25f;      // meters between wake packets
inline constexpr float kWaterMinimumSpeed = 0.15f;      // meters per second below which resting jitter is ignored
inline constexpr float kWaterImpulseSpeed = 8.0f;       // impact speed giving the maximum ripple strength

struct WaterBodySample {
  ObjectHandle object;
  Bounds bounds;  // world collider bounds, including rotation and scale
  Vec3 velocity;
};

class WaterInteractions {
 public:
  void reset(const SceneDesc& desc);
  bool enabled() const { return enabled_; }
  // Turns on once the scene has water it did not have when it was reset (River.new's), and has
  // the next step look for the scene's water surfaces again, primes included: a script asking
  // Water.height_at right after River.new or Waterfall.new finds the new surface.
  void notice_water(const SceneDesc& desc);
  // Has the next step, primes included, look for the scene's water surfaces again: an object just
  // spawned may be a copy of one with water.
  void rescan() { stale_ = true; }
  // Invalidates a script teleport's old sample: it is a new starting pose, not an impact sweep.
  void forget(ObjectHandle body);
  // A zero delta primes new bodies without aging or emitting. Only positive finite steps simulate.
  void step(const Scene& scene, const SceneDesc& desc, const std::vector<WaterBodySample>& bodies, float delta);
  // Where the waves are when the next step's bodies were sampled (scene/water_waves.hpp's clock):
  // bodies are met by the surface the waves make, so one that rides them stirs nothing.
  void set_wave_clock(double seconds) { wave_seconds_ = seconds; }
  const WaterRippleSnapshot& snapshot() const { return snapshot_; }
  // The scene's water surfaces as the last step found them (a priming step looks only while none
  // were found or new water materials came, so a world just loaded, or water just added, has them
  // before its next step).
  const std::vector<WaterSurface>& surfaces() const { return geometry_.surfaces(); }

 private:
  struct Contact {
    ObjectHandle body;
    ObjectHandle surface;
    std::size_t primitive = 0;
    double emitted = -kWaterImpulseCooldown;
    Vec3 wake_origin;
    bool wet = false;
  };
  void age(float delta);
  bool needs_finding() const;
  const std::vector<WaterSurface>& find_surfaces(const Scene& scene, const SceneDesc& desc);
  void discard_dead(const Scene& scene);
  void interact(const WaterSurface& surface, const WaterBodySample& before_waves, const WaterBodySample& body_waves,
                float delta);
  void prune_contacts(const std::vector<WaterSurface>& surfaces, const std::vector<WaterBodySample>& bodies,
                      float delta);
  bool active_contact(const Contact& contact, const std::vector<WaterSurface>& surfaces,
                      const std::vector<WaterBodySample>& bodies, float delta) const;
  void respond(Contact& contact, const WaterSurface& surface, const WaterBodySample& before,
               const WaterBodySample& body, const WaterSweep& sweep, float speed);
  void wake(Contact& contact, const WaterSurface& surface, const WaterBodySample& body, float speed);
  Contact* contact_for(const WaterSurface& surface, const WaterBodySample& before);
  void emit(Contact& contact, const WaterSurface& surface, const WaterBodySample& body, Vec3 point, float speed);
  const WaterBodySample* previous(ObjectHandle body) const;
  void keep_bodies(const Scene& scene, const std::vector<WaterBodySample>& bodies);
  void prime(const Scene& scene, const std::vector<WaterBodySample>& bodies);
  void interact_body(const Scene& scene, const std::vector<WaterSurface>& surfaces, const WaterBodySample& body,
                     float delta);
  void simulate(const Scene& scene, const SceneDesc& desc, const std::vector<WaterBodySample>& bodies, float delta);

  bool enabled_ = false;
  bool stale_ = false;              // water materials or objects came since the surfaces were last found
  std::size_t materials_seen_ = 0;  // how many materials notice_water last looked through
  std::uint64_t next_serial_ = 1;
  WaterRippleSnapshot snapshot_;
  double wave_seconds_ = 0.0;
  WaterGeometryCache geometry_;
  std::vector<WaterBodySample> previous_;
  std::vector<Contact> contacts_;
};

}  // namespace redgem
