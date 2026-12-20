// The waves of still water as the simulation computes them. That they are the ones drawn is a render
// test's to say (tests/render_system/water_render_test.cpp).

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

#include "scene/water_waves.hpp"

using namespace redgem;

namespace {

constexpr float kHeight = 0.8f;
constexpr float kLength = 12.0f;
constexpr int kMoments = 400;
constexpr double kBetween = 0.05;  // seconds
constexpr float kVisible = 0.3f;   // of the tallest, what some wave reaches in that time
constexpr float kX = 3.0f;
constexpr float kZ = -7.0f;

WaterDesc sea() {
  WaterDesc water;
  water.enabled = true;
  water.wave_height = kHeight;
  water.wavelength = kLength;
  return water;
}

float highest(const WaterDesc& water, float below = 0.0f) {
  float most = 0.0f;
  for (int i = 0; i < kMoments; ++i)
    most = std::max(most, std::fabs(water_heave(water, kX, kZ, i * kBetween, below).height));
  return most;
}

}  // namespace

TEST_CASE("waves lift and lower the surface, never farther than their height") {
  CHECK(highest(sea()) > kHeight * kVisible);
  CHECK(highest(sea()) <= kHeight);
}

TEST_CASE("the rate the water rises at is how its height changes") {
  constexpr double kStep = 0.01;
  constexpr float kTolerance = 0.01f;
  for (int i = 0; i < kMoments; ++i) {
    const double now = i * kBetween;
    const float before = water_heave(sea(), kX, kZ, now - kStep).height;
    const float after = water_heave(sea(), kX, kZ, now + kStep).height;
    const float measured = (after - before) / static_cast<float>(kStep + kStep);
    CHECK(std::fabs(water_heave(sea(), kX, kZ, now).rate - measured) < kTolerance);
  }
}

TEST_CASE("deep water hardly moves") {
  CHECK(highest(sea(), kLength) < highest(sea()) * 0.01f);
  CHECK(water_heave(sea(), kX, kZ, 1.0, -1.0f).height == water_heave(sea(), kX, kZ, 1.0).height);
}

TEST_CASE("flat water, stopped water and water that flows do not heave") {
  WaterDesc water = sea();
  water.wave_height = 0.0f;
  CHECK(highest(water) == 0.0f);
  water = sea();
  water.speed = 0.0f;
  CHECK(water_heave(water, kX, kZ, 1.0).height == water_heave(water, kX, kZ, 9.0).height);
  CHECK(water_heave(water, kX, kZ, 1.0).rate == 0.0f);
  water = sea();
  water.flow = WaterFlow::River;
  CHECK(water_heave_limit(water) == 0.0f);
  CHECK(highest(water) == 0.0f);
}
