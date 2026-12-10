#include "scene/fall_mist.hpp"

namespace redgem {
namespace {

constexpr float kMistRate = 12.0f;    // puffs a second
constexpr float kMistLife = 4.5f;     // seconds
constexpr float kMistSpeed = 0.6f;    // m/s out of the foot
constexpr float kMistSpread = 80.0f;  // degrees from straight up: they drift off every way
constexpr float kMistRise = -0.02f;   // of the world's gravity: the spray's air carries them up a little
constexpr float kMistSoft = 1.5f;     // meters a puff fades over where it meets the water or the rocks
// Droplets send most of the sun's light on forward: the mist glows seen against the sun, and is a
// faint veil with the sun behind the eye.
constexpr float kMistScatter = 0.4f;
// A cool white, as a color picker shows it: water droplets send back most light, a little less red.
constexpr Vec3 kMistColor{0.85f, 0.88f, 0.9f};
// How see-through a puff is over its life: it fades in, then thins out as it grows. Faint enough
// that ten over each other still let through more than half of what is behind them: the falling
// water shows through it, not a glowing haze.
constexpr int kMistKeys = 6;
constexpr std::array<float, kMistKeys> kMistAlpha{0.0f, 0.06f, 0.05f, 0.035f, 0.015f, 0.0f};
constexpr std::array<float, kMistKeys> kMistSize{0.8f, 1.6f, 2.4f, 3.2f, 3.8f, 4.2f};  // meters across

static_assert(kMistKeys <= kMaxLifeKeys, "the mist's keys fit a particle's");

OverLife<float> over_life(const std::array<float, kMistKeys>& keys) {
  OverLife<float> values;
  for (int i = 0; i < kMistKeys; ++i) values.keys[static_cast<std::size_t>(i)] = keys[static_cast<std::size_t>(i)];
  values.count = kMistKeys;
  return values;
}

ParticleLook mist_look(float opacity) {
  ParticleLook look;
  look.size = over_life(kMistSize);
  look.alpha = over_life(kMistAlpha);
  for (float& key : look.alpha.keys) key *= opacity;
  look.color = steady(kMistColor);
  look.lit = true;
  look.soft = kMistSoft;
  look.scatter = kMistScatter;
  return look;
}

}  // namespace

FallMist fall_mist(float opacity) {
  FallMist mist;
  mist.burst.direction = Vec3::up();
  mist.burst.spread_degrees = kMistSpread;
  mist.burst.speed = kMistSpeed;
  mist.burst.life = kMistLife;
  mist.burst.gravity = kMistRise;
  mist.burst.look = mist_look(opacity);
  mist.rate = kMistRate;
  return mist;
}

}  // namespace redgem
