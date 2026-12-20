// The quality a game starts at on each kind of graphics card, before its player chooses one.
#include <doctest/doctest.h>

#include <string>

#include "render/device_quality.hpp"

using namespace redgem;

namespace {

constexpr int kSixGigabytes = 6141;  // as NVIDIA's driver tells a "6 GB" card
constexpr int kTwelveGigabytes = 12282;
constexpr int kThreeGigabytes = 3072;

DeviceTraits desktop(const std::string& renderer, int major, int minor, std::optional<int> memory = std::nullopt) {
  DeviceTraits device;
  device.renderer = renderer;
  device.gl_major = major;
  device.gl_minor = minor;
  device.memory_mb = memory;
  return device;
}

DeviceTraits phone(const std::string& renderer, int major, int minor) {
  DeviceTraits device = desktop(renderer, major, minor);
  device.mobile = true;
  return device;
}

}  // namespace

TEST_CASE("nothing known of the card: high") {
  CHECK(device_quality(DeviceTraits{}) == kUnknownDeviceQuality);
  CHECK(kUnknownDeviceQuality == QualityPreset::High);
}

TEST_CASE("a card of its own draws high, however big: ultra is the player's to choose") {
  CHECK(device_quality(desktop("NVIDIA GeForce RTX 4050 Laptop GPU/PCIe/SSE2", 4, 6, kSixGigabytes)) ==
        QualityPreset::High);
  CHECK(device_quality(desktop("NVIDIA GeForce RTX 4090/PCIe/SSE2", 4, 6, kTwelveGigabytes * 2)) ==
        QualityPreset::High);
  CHECK(device_quality(desktop("AMD Radeon RX 7800 XT (radeonsi, navi32, LLVM 17.0.6)", 4, 6)) == QualityPreset::High);
  CHECK(device_quality(desktop("Mesa Intel(R) Arc(tm) A770 Graphics (DG2)", 4, 6)) == QualityPreset::High);
}

TEST_CASE("a card of its own that is small or old draws medium") {
  CHECK(device_quality(desktop("NVIDIA GeForce GTX 1060 3GB/PCIe/SSE2", 4, 6, kThreeGigabytes)) ==
        QualityPreset::Medium);
  CHECK(device_quality(desktop("NVIDIA GeForce 9800 GT/PCIe/SSE2", 3, 3)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("NVIDIA GeForce GTX 680M/PCIe/SSE2", 4, 6)) == QualityPreset::High);  // not a chip
}

TEST_CASE("a computer's own chip draws medium, or low when it is old") {
  CHECK(device_quality(desktop("Mesa Intel(R) UHD Graphics 620 (KBL GT2)", 4, 6)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("AMD Radeon Graphics (radeonsi, renoir, LLVM 15.0.7)", 4, 6)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("AMD Radeon(TM) Graphics", 4, 6)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("Intel(R) HD Graphics 4000", 4, 0)) == QualityPreset::Low);
  CHECK(device_quality(desktop("Apple M2", 4, 1)) == QualityPreset::Medium);  // (a Mac offers 4.1 at most)
  CHECK(device_quality(desktop("AMD Radeon(TM) Vega 8 Graphics", 4, 6)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("AMD Radeon 780M (radeonsi, phoenix, LLVM 17.0.6)", 4, 6)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("Mesa Intel(R) Arc(tm) Graphics (MTL)", 4, 6)) == QualityPreset::Medium);
  CHECK(device_quality(desktop("Intel(R) Iris(R) Xe Graphics", 0, 0)) == QualityPreset::Medium);  // version untold
}

TEST_CASE("a phone draws medium on OpenGL ES 3.2, low below") {
  CHECK(device_quality(phone("Adreno (TM) 740", 3, 2)) == QualityPreset::Medium);
  CHECK(device_quality(phone("Mali-G52 MC2", 3, 1)) == QualityPreset::Low);
}

TEST_CASE("a driver drawing on the processor draws low") {
  CHECK(device_quality(desktop("llvmpipe (LLVM 15.0.7, 256 bits)", 4, 5)) == QualityPreset::Low);
  CHECK(device_quality(desktop("Google SwiftShader", 3, 0)) == QualityPreset::Low);
  CHECK(device_quality(desktop("Apple Software Renderer", 4, 1)) == QualityPreset::Low);        // a Mac's
  CHECK(device_quality(desktop("SVGA3D; build: RELEASE; LLVM;", 4, 1)) == QualityPreset::Low);  // a virtual machine
}

TEST_CASE("a 3.3 context is raised to what the card's extensions mark, and a phone's is left as told") {
  DeviceTraits card = desktop("NVIDIA GeForce RTX 4050 Laptop GPU/PCIe/SSE2", 3, 3, kSixGigabytes);
  CHECK(device_quality(card) == QualityPreset::Medium);  // (as a 3.3 context alone tells it)
  raise_to_extensions(card, {});
  CHECK(card.gl_minor == 3);  // (no mark: as told)
  raise_to_extensions(card, {"GL_ARB_compute_shader", "GL_ARB_direct_state_access", "GL_KHR_debug"});
  CHECK(card.gl_major == 4);
  CHECK(card.gl_minor == 5);
  CHECK(device_quality(card) == QualityPreset::High);
  DeviceTraits old = desktop("Intel(R) HD Graphics 4000", 3, 3);
  raise_to_extensions(old, {"GL_ARB_tessellation_shader"});
  CHECK(old.gl_major == 4);
  CHECK(old.gl_minor == 0);
  CHECK(device_quality(old) == QualityPreset::Low);
  DeviceTraits newer = desktop("NVIDIA", 4, 6);
  raise_to_extensions(newer, {"GL_ARB_tessellation_shader"});  // never lowered
  CHECK(newer.gl_minor == 6);
  DeviceTraits handset = phone("Mali-G52 MC2", 3, 1);
  raise_to_extensions(handset, {"GL_ARB_direct_state_access"});
  CHECK(handset.gl_minor == 1);
}

TEST_CASE("the log says what was picked, and for what") {
  const std::string said = device_quality_said(desktop("NVIDIA GeForce RTX 4050 Laptop GPU", 4, 6, kSixGigabytes));
  CHECK(said.find("high") != std::string::npos);
  CHECK(said.find("RTX 4050") != std::string::npos);
  CHECK(said.find("4.6") != std::string::npos);
  CHECK(said.find("6141") != std::string::npos);
}
