#!/usr/bin/env python3
"""Writes the river showcase's water sounds: a river's babble and a waterfall's roar, each a few
seconds that loop without a seam. Synthesized from noise, so there is nobody to credit.

    python3 -I tools/assets/make_water_sounds.py
"""
import math
import os
import random
import struct
import wave

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SOUNDS = os.path.join(REPO_ROOT, "games", "river", "sounds")
SAMPLE_RATE = 22050
SECONDS = 4.0
CROSSFADE_SECONDS = 0.5     # the end fades into the start: the loop has no seam
PEAK = 0.8                  # of full scale
FULL_SCALE = 32767
SEED = 11

# A river: rushing noise from about 300 Hz to 5 kHz, with bubbles (short tones that rise as they
# ring out) and a slow swell.
RIVER_BAND_HZ = (300.0, 5000.0)
RIVER_BUBBLES_PER_SECOND = 28.0
RIVER_BUBBLE_HZ = (350.0, 1400.0)
RIVER_BUBBLE_RISE = 2.2     # times its starting pitch by the time it has rung out
RIVER_BUBBLE_SECONDS = (0.02, 0.07)
RIVER_BUBBLE_LEVEL = 0.35
RIVER_SWELL_HZ = 0.5
RIVER_SWELL_DEPTH = 0.15
# A waterfall: a deep, broad roar from about 60 Hz to 3 kHz and a hiss over it.
FALL_BAND_HZ = (60.0, 3000.0)
FALL_HISS_HZ = (2000.0, 8000.0)
FALL_HISS_LEVEL = 0.25


def one_pole(cutoff_hz):
    """The feedback coefficient of a one-pole filter with this cutoff."""
    return math.exp(-math.tau * cutoff_hz / SAMPLE_RATE)


def band_noise(rng, count, band, order=2):
    """White noise through `order` low-pass and high-pass one-pole stages at the band's edges."""
    low, high = band
    keep_high, keep_low = one_pole(high), one_pole(low)
    samples = [rng.uniform(-1.0, 1.0) for _ in range(count)]
    for _ in range(order):
        samples = low_pass(samples, keep_high)
        samples = high_pass(samples, keep_low)
    return samples


def low_pass(samples, keep):
    out, last = [], 0.0
    for value in samples:
        last = keep * last + (1.0 - keep) * value
        out.append(last)
    return out


def high_pass(samples, keep):
    smooth = low_pass(samples, keep)
    return [value - slow for value, slow in zip(samples, smooth, strict=True)]


def bubbles(rng, count):
    out = [0.0] * count
    for _ in range(int(RIVER_BUBBLES_PER_SECOND * count / SAMPLE_RATE)):
        start = rng.randrange(count)
        pitch = rng.uniform(*RIVER_BUBBLE_HZ)
        length = rng.uniform(*RIVER_BUBBLE_SECONDS)
        add_bubble(out, start, pitch, length, rng.uniform(0.3, 1.0))
    return out


def add_bubble(out, start, pitch, length, level):
    phase = 0.0
    steps = int(length * SAMPLE_RATE)
    for step in range(steps):
        share = step / steps
        phase += math.tau * pitch * (1.0 + (RIVER_BUBBLE_RISE - 1.0) * share) / SAMPLE_RATE
        out[(start + step) % len(out)] += level * math.sin(phase) * (1.0 - share) ** 2


def normalized(samples):
    loudest = max(abs(value) for value in samples) or 1.0
    return [value / loudest for value in samples]


def looped(samples, loop):
    """The first `loop` samples, their end faded into the samples that follow them."""
    fade = int(CROSSFADE_SECONDS * SAMPLE_RATE)
    out = samples[:loop]
    for step in range(fade):
        share = step / fade
        out[step] = samples[loop + step] * (1.0 - share) + samples[step] * share
    return out


def river(rng, count):
    rush = normalized(band_noise(rng, count, RIVER_BAND_HZ))
    babble = normalized(bubbles(rng, count))
    swell = [1.0 - RIVER_SWELL_DEPTH * (0.5 + 0.5 * math.sin(math.tau * RIVER_SWELL_HZ * i / SAMPLE_RATE))
             for i in range(count)]
    return [(r + RIVER_BUBBLE_LEVEL * b) * s for r, b, s in zip(rush, babble, swell, strict=True)]


def waterfall(rng, count):
    roar = normalized(band_noise(rng, count, FALL_BAND_HZ, order=3))
    hiss = normalized(band_noise(rng, count, FALL_HISS_HZ))
    return [r + FALL_HISS_LEVEL * h for r, h in zip(roar, hiss, strict=True)]


def write(name, samples):
    path = os.path.join(SOUNDS, name)
    os.makedirs(SOUNDS, exist_ok=True)
    loud = normalized(samples)
    with wave.open(path, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(SAMPLE_RATE)
        out.writeframes(b"".join(struct.pack("<h", int(value * PEAK * FULL_SCALE)) for value in loud))
    print(f"wrote {path}")


def main():
    rng = random.Random(SEED)
    loop = int(SECONDS * SAMPLE_RATE)
    count = loop + int(CROSSFADE_SECONDS * SAMPLE_RATE)
    write("river.wav", looped(river(rng, count), loop))
    write("waterfall.wav", looped(waterfall(rng, count), loop))


main()
