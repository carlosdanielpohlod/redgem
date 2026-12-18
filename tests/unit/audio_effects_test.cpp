// The sample math of the mix groups' effects, and the rack that runs it for each sound with no
// device: buffers in, buffers out.

#include <doctest/doctest.h>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <vector>

#include "audio/audio_effects.hpp"
#include "audio/effect_rack.hpp"

using namespace redgem;

namespace {

constexpr float kLowCutoff = 200.0f;
constexpr float kHalfShare = 0.5f;
constexpr std::size_t kFrames = 4800;       // a tenth of a second
constexpr std::size_t kTailFrames = 48000;  // a second
constexpr float kSettledShare = 0.99f;
constexpr float kMuffledShare = 0.05f;
constexpr float kLoudestTail = 1.0f;
constexpr float kHighCutoff = 2000.0f;
constexpr int kPeriods = 20;  // device periods of a tenth of a second: two seconds
constexpr std::size_t kHalves = 2;
constexpr float kCdSampleRate = 44100.0f;         // frames a second, the other common device rate
constexpr float kTimeConstantShare = 0.632f;      // of a steady level, reached after one time constant (1 - 1/e)
constexpr float kSameSeconds = 0.01f;             // within a percent is the same time (a frame of rounding)
constexpr std::size_t kFirstEchoFrames = 1601;    // the shortest comb delay, at kEffectSampleRate
constexpr std::size_t kFirstEchoCdFrames = 1471;  // the same delay at kCdSampleRate

// Interleaved stereo frames, both channels the same.
std::vector<float> frames_of(std::size_t count, float value) {
  return std::vector<float>(count * kEffectChannels, value);
}
// The highest frequency there is: every frame the other way.
std::vector<float> alternating(std::size_t count) {
  std::vector<float> frames(count * kEffectChannels);
  for (std::size_t sample = 0; sample < frames.size(); ++sample)
    frames[sample] = (sample / kEffectChannels) % kHalves != 0 ? -1.0f : 1.0f;
  return frames;
}
float loudest(const std::vector<float>& frames, std::size_t from = 0) {
  float most = 0.0f;
  for (std::size_t sample = from; sample < frames.size(); ++sample) most = std::max(most, std::fabs(frames[sample]));
  return most;
}
float energy(const std::vector<float>& frames, std::size_t from, std::size_t to) {
  float sum = 0.0f;
  for (std::size_t sample = from; sample < to; ++sample) sum += frames[sample] * frames[sample];
  return sum;
}
// The first frame anything is heard in, on the left channel (the count of frames when nothing is).
std::size_t first_heard_frame(const std::vector<float>& frames) {
  const std::size_t count = frames.size() / kEffectChannels;
  for (std::size_t frame = 0; frame < count; ++frame) {
    if (frames[frame * kEffectChannels] != 0.0f) return frame;
  }
  return count;
}
// Frames for a low-pass fed a steady level to reach one time constant of it: its cutoff, as a time.
std::size_t settle_frames(LowPass& filter) {
  for (std::size_t frame = 1; frame <= kTailFrames; ++frame) {
    auto steady = frames_of(1, 1.0f);
    filter.process(steady.data(), 1);
    if (steady.front() >= kTimeConstantShare) return frame;
  }
  return kTailFrames;
}
std::size_t settle_frames(EffectRack& rack, EffectSlot slot) {
  for (std::size_t frame = 1; frame <= kTailFrames; ++frame) {
    auto steady = frames_of(1, 1.0f);
    rack.process_voice(slot, steady.data(), 1);
    if (steady.front() >= kTimeConstantShare) return frame;
  }
  return kTailFrames;
}
// The first frame a click's reverb comes back in.
std::size_t first_echo_frame(Reverb& room) {
  auto click = frames_of(kFrames, 0.0f);
  click[0] = click[1] = 1.0f;
  auto tail = frames_of(kFrames, 0.0f);
  room.process(click.data(), tail.data(), kFrames);
  return first_heard_frame(tail);
}

}  // namespace

TEST_CASE("a low-pass lets a steady level through and takes the highest frequencies out") {
  LowPass filter;
  filter.set_cutoff(kLowCutoff);
  auto steady = frames_of(kFrames, kHalfShare);
  filter.process(steady.data(), kFrames);
  CHECK(steady.back() == doctest::Approx(kHalfShare).epsilon(1.0f - kSettledShare));
  filter.reset();
  auto high = alternating(kFrames);
  filter.process(high.data(), kFrames);
  CHECK(loudest(high, high.size() / kHalves) < kMuffledShare);
}

TEST_CASE("a low-pass with no cutoff changes nothing, and a higher cutoff keeps more") {
  LowPass open;
  open.set_cutoff(std::nullopt);
  auto frames = alternating(kFrames);
  open.process(frames.data(), kFrames);
  CHECK(frames == alternating(kFrames));
  LowPass low, high;
  low.set_cutoff(kLowCutoff);
  high.set_cutoff(kHighCutoff);
  CHECK(low.coefficient() < high.coefficient());
  CHECK(high.coefficient() < 1.0f);
}

TEST_CASE("the reverb of silence is silence, and a click rings on after it and dies away") {
  Reverb silent;
  const auto quiet = frames_of(kFrames, 0.0f);
  auto out = frames_of(kFrames, 0.0f);
  silent.process(quiet.data(), out.data(), kFrames);
  CHECK(loudest(out) == 0.0f);
  Reverb room;
  auto click = frames_of(kTailFrames, 0.0f);
  click[0] = click[1] = 1.0f;
  auto tail = frames_of(kTailFrames, 0.0f);
  room.process(click.data(), tail.data(), kTailFrames);
  const std::size_t tenth = kFrames * kEffectChannels;
  CHECK(energy(tail, 0, tenth) > 0.0f);
  CHECK(energy(tail, tail.size() - tenth, tail.size()) < energy(tail, tenth, kHalves * tenth));
  CHECK(loudest(tail) < kLoudestTail);
  CHECK(std::isfinite(energy(tail, 0, tail.size())));
}

TEST_CASE("the reverb adds to what is in the mix already") {
  Reverb room;
  const auto steady = frames_of(kFrames, kHalfShare);
  auto mix = frames_of(kFrames, kHalfShare);
  room.process(steady.data(), mix.data(), kFrames);
  CHECK(mix.front() == doctest::Approx(kHalfShare));  // (nothing came back from the lines yet)
  CHECK(mix.back() != doctest::Approx(kHalfShare));
}

TEST_CASE("a cutoff is the same Hz at 44.1 kHz as at 48 kHz") {
  LowPass tuned, cd(kCdSampleRate);
  tuned.set_cutoff(kLowestCutoff);
  cd.set_cutoff(kLowestCutoff);
  const std::size_t tuned_frames = settle_frames(tuned);
  const std::size_t cd_frames = settle_frames(cd);
  CHECK(cd_frames < tuned_frames);  // (fewer frames a second, the same seconds)
  CHECK(static_cast<float>(cd_frames) / kCdSampleRate ==
        doctest::Approx(static_cast<float>(tuned_frames) / kEffectSampleRate).epsilon(kSameSeconds));
}

TEST_CASE("the reverb's delays last as long at 44.1 kHz as at 48 kHz") {
  Reverb tuned, cd(kCdSampleRate);
  CHECK(first_echo_frame(tuned) == kFirstEchoFrames);
  CHECK(first_echo_frame(cd) == kFirstEchoCdFrames);
  CHECK(static_cast<float>(kFirstEchoCdFrames) / kCdSampleRate ==
        doctest::Approx(static_cast<float>(kFirstEchoFrames) / kEffectSampleRate).epsilon(kSameSeconds));
}

TEST_CASE("a rate that is not usable runs the effects at the tuned rate") {
  LowPass tuned, silent(0.0f), backwards(-kCdSampleRate);
  for (LowPass* filter : {&tuned, &silent, &backwards}) filter->set_cutoff(kLowCutoff);
  CHECK(silent.coefficient() == tuned.coefficient());
  CHECK(backwards.coefficient() == tuned.coefficient());
  Reverb room(std::numeric_limits<float>::quiet_NaN());
  CHECK(first_echo_frame(room) == kFirstEchoFrames);
}

TEST_CASE("group effects are valid within their ranges only") {
  CHECK(valid_group_effects(GroupEffects{}));
  CHECK(valid_group_effects(GroupEffects{kLowestCutoff, kFullReverb}));
  CHECK_FALSE(valid_group_effects(GroupEffects{kLowestCutoff * kHalfShare, kNoReverb}));
  CHECK_FALSE(valid_group_effects(GroupEffects{kHighestCutoff + kLowCutoff, kNoReverb}));
  CHECK_FALSE(valid_group_effects(GroupEffects{std::nullopt, kFullReverb + kHalfShare}));
  CHECK_FALSE(valid_group_effects(GroupEffects{std::numeric_limits<float>::quiet_NaN(), kNoReverb}));
}

TEST_CASE("the rack filters each sound in its slot and leaves the others as they were") {
  EffectRack rack;
  const auto muffled = rack.claim();
  const auto clear = rack.claim();
  REQUIRE(muffled);
  REQUIRE(clear);
  CHECK(*muffled != *clear);
  rack.set_effects(*muffled, VoiceEffects{kLowCutoff, kNoReverb, MixGroup::Effects});
  auto first = alternating(kFrames);
  auto second = alternating(kFrames);
  rack.process_voice(*muffled, first.data(), kFrames);
  rack.process_voice(*clear, second.data(), kFrames);
  CHECK(loudest(first, first.size() / kHalves) < kMuffledShare);
  CHECK(second == alternating(kFrames));
}

TEST_CASE("a sound's send reaches its group's reverb in the mix, at the sound's volume") {
  EffectRack rack;
  const auto slot = rack.claim();
  REQUIRE(slot);
  rack.set_effects(*slot, VoiceEffects{std::nullopt, kFullReverb, MixGroup::Voice});
  auto mix = frames_of(kFrames, 0.0f);
  rack.process_mix(mix.data(), kFrames);  // (no sound sent yet: the bus is silent)
  CHECK(loudest(mix) == 0.0f);
  auto sound = frames_of(kFrames, kHalfShare);
  rack.process_voice(*slot, sound.data(), kFrames);
  rack.process_mix(mix.data(), kFrames);
  const float loud = energy(mix, 0, mix.size());
  CHECK(loud > 0.0f);
  rack.set_volume(*slot, 0.0f);
  auto after = frames_of(kFrames, 0.0f);
  for (int period = 0; period < kPeriods; ++period) {
    rack.process_voice(*slot, sound.data(), kFrames);
    std::fill(after.begin(), after.end(), 0.0f);
    rack.process_mix(after.data(), kFrames);
  }
  CHECK(energy(after, 0, after.size()) < loud);  // (a silent sound sends nothing; the tail dies)
}

TEST_CASE("a low-pass turned on again starts from silence, not from where it was turned off") {
  EffectRack rack;
  const auto slot = rack.claim();
  REQUIRE(slot);
  rack.set_effects(*slot, VoiceEffects{kLowCutoff, kNoReverb, MixGroup::Effects});
  for (int period = 0; period < kPeriods; ++period) {
    auto loud = frames_of(kFrames, kHalfShare);
    rack.process_voice(*slot, loud.data(), kFrames);
  }
  rack.set_effects(*slot, VoiceEffects{});
  rack.set_effects(*slot, VoiceEffects{kLowCutoff, kNoReverb, MixGroup::Effects});
  auto quiet = frames_of(kFrames, 0.0f);
  rack.process_voice(*slot, quiet.data(), kFrames);
  CHECK(loudest(quiet) == 0.0f);
}

TEST_CASE("closing the buses ends the reverbs and their tails") {
  EffectRack rack;
  const auto slot = rack.claim();
  REQUIRE(slot);
  rack.set_effects(*slot, VoiceEffects{std::nullopt, kFullReverb, MixGroup::Voice});
  auto sound = frames_of(kFrames, kHalfShare);
  auto mix = frames_of(kFrames, 0.0f);
  rack.process_voice(*slot, sound.data(), kFrames);
  rack.process_mix(mix.data(), kFrames);
  rack.set_effects(*slot, VoiceEffects{});
  rack.close_buses();
  std::fill(mix.begin(), mix.end(), 0.0f);
  rack.process_mix(mix.data(), kFrames);
  CHECK(loudest(mix) == 0.0f);
}

TEST_CASE("the rack retunes its slots and rebuilds its buses at a new device rate") {
  EffectRack rack;
  const auto slot = rack.claim();
  REQUIRE(slot);
  const VoiceEffects effects{kLowestCutoff, kFullReverb, MixGroup::Voice};
  rack.set_effects(*slot, effects);  // (its filter set and its bus opened at the tuned rate)
  rack.set_sample_rate(kCdSampleRate);
  auto click = frames_of(kFrames, 0.0f);
  click[0] = click[1] = 1.0f;
  rack.process_voice(*slot, click.data(), kFrames);
  auto mix = frames_of(kFrames, 0.0f);
  rack.process_mix(mix.data(), kFrames);
  CHECK(first_heard_frame(mix) == kFirstEchoCdFrames);  // (the bus rebuilt for 44.1 kHz)
  rack.set_effects(*slot, VoiceEffects{});              // (off and on again: the filter from silence)
  rack.set_effects(*slot, effects);
  LowPass tuned;
  tuned.set_cutoff(kLowestCutoff);
  const float tuned_seconds = static_cast<float>(settle_frames(tuned)) / kEffectSampleRate;
  const std::size_t cd_frames = settle_frames(rack, *slot);
  CHECK(static_cast<float>(cd_frames) / kCdSampleRate == doctest::Approx(tuned_seconds).epsilon(kSameSeconds));
  const auto late = rack.claim();  // (claimed at the new rate, it settles in the same frames)
  REQUIRE(late);
  rack.set_effects(*late, VoiceEffects{kLowestCutoff, kNoReverb, MixGroup::Effects});
  CHECK(settle_frames(rack, *late) == cd_frames);
}

TEST_CASE("the rack has a slot for every sound at once and one more, given back when released") {
  EffectRack rack;
  std::vector<EffectSlot> slots;
  for (std::size_t count = 0; count < kEffectSlots; ++count) {
    const auto slot = rack.claim();
    REQUIRE(slot);
    slots.push_back(*slot);
  }
  CHECK_FALSE(rack.claim().has_value());
  rack.release(slots.front());
  CHECK(rack.claim() == slots.front());
}
