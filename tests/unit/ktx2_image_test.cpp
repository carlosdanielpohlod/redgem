#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/gpu_texture_formats.hpp"
#include "core/image_header.hpp"
#include "core/ktx2_header.hpp"
#include "core/ktx2_image.hpp"
#include "core/safe_path.hpp"
#include "editor/document/glb_images.hpp"
#include "scene/gltf/gltf_budget.hpp"
#include "scene/gltf/gltf_loader.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using nlohmann::json;

namespace {

// tests/fixtures/images/*.ktx2, made by tools/assets/make_ktx2_fixtures.py.
constexpr const char* kOpaqueFixture = "etc1s_opaque";  // ETC1S, 16 x 8, red left half, blue right half
constexpr const char* kAlphaFixture = "uastc_alpha";    // UASTC + Zstandard, 8 x 8, white, see-through bottom half
constexpr std::uint32_t kOpaqueWidth = 16;
constexpr std::uint32_t kOpaqueHeight = 8;
constexpr std::uint32_t kOpaqueLevels = 5;  // 16x8, 8x4, 4x2, 2x1, 1x1
constexpr std::uint32_t kAlphaSide = 8;
constexpr std::uint32_t kAlphaLevels = 4;  // 8x8, 4x4, 2x2, 1x1
constexpr std::size_t kRgbaBytes = 4;
constexpr std::uint32_t kBlockSide = 4;
constexpr std::size_t kSmallBlockBytes = 8;   // BC1, ETC1
constexpr std::size_t kLargeBlockBytes = 16;  // BC3, ASTC 4x4, ETC2 with alpha
// What a compressed picture's colors come back as, give or take its loss.
constexpr int kBright = 200;
constexpr int kDark = 60;
// Header fields the refusal cases change (see ktx2_header.cpp).
constexpr std::size_t kVkFormatAt = 12;
constexpr std::size_t kDepthAt = 28;
constexpr std::size_t kLayerCountAt = 32;
constexpr std::size_t kFaceCountAt = 36;
constexpr std::size_t kLevelCountAt = 40;
constexpr std::size_t kSupercompressionAt = 44;
constexpr std::size_t kLevelIndexAt = 80;
constexpr std::size_t kKeyValuesLengthTopAt = 63;      // the high byte of the key/value data's length
constexpr std::size_t kFirstLevelUnpackedTopAt = 103;  // the high byte of the first level's uncompressed length
constexpr std::size_t kDescriptorOffsetAt = 48;        // where the data format descriptor is (32 bits)
constexpr std::size_t kColorModelInDescriptor = 12;    // its color model's byte, from its start
constexpr std::uint8_t kRgbColorModel = 1;             // KHR_DF_MODEL_RGBSDA: not Basis data
constexpr std::uint8_t kAllBits = 0xFF;
constexpr std::uint8_t kSomeVkFormat = 37;  // VK_FORMAT_R8G8B8A8_UNORM
constexpr std::uint8_t kCubeFaces = 6;
constexpr std::uint8_t kTwoLayers = 2;
constexpr std::uint32_t kHalving = 2;  // each mipmap level is half the one before it
constexpr std::uint8_t kUnknownSupercompression = 3;
constexpr std::uint8_t kTooManyLevels = kOpaqueLevels + 1;
constexpr std::uint8_t kCanary = 0xda;
constexpr int kFallbackImage = 0;
constexpr int kKtx2Image = 1;

std::vector<std::uint8_t> ktx2_bytes(const std::string& name) {
  const auto bytes = read_file_up_to(test::fixture("images/" + name + ".ktx2"), kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  return *bytes;
}

std::size_t blocks(ImageSize size) {
  return std::size_t{(size.width + kBlockSide - 1) / kBlockSide} * ((size.height + kBlockSide - 1) / kBlockSide);
}

std::size_t expected_bytes(GpuBlockFormat format, ImageSize size) {
  switch (format) {
    case GpuBlockFormat::Bc1Rgb:
    case GpuBlockFormat::Etc1Rgb:
      return blocks(size) * kSmallBlockBytes;
    case GpuBlockFormat::Rgba8:
      return std::size_t{size.width} * size.height * kRgbaBytes;
    default:
      return blocks(size) * kLargeBlockBytes;
  }
}

// Every level is half the one before it (never under a pixel), holding exactly what its format takes.
void check_levels(const TranscodedPicture& picture, ImageSize full, std::uint32_t levels) {
  REQUIRE(picture.levels.size() == levels);
  ImageSize size = full;
  for (const TranscodedLevel& level : picture.levels) {
    CHECK(level.size.width == size.width);
    CHECK(level.size.height == size.height);
    CHECK(level.bytes.size() == expected_bytes(picture.format, size));
    size = ImageSize{std::max(size.width / kHalving, 1u), std::max(size.height / kHalving, 1u)};
  }
}

// What a KTX2 picture that brought its mipmaps counts toward a scene's decoded memory: every
// level at the largest compressed format's size.
std::size_t counted_bytes(ImageSize full, std::uint32_t levels) {
  std::size_t bytes = 0;
  ImageSize size = full;
  for (std::uint32_t level = 0; level < levels; ++level) {
    bytes += expected_bytes(GpuBlockFormat::Bc3Rgba, size);
    size = ImageSize{std::max(size.width / kHalving, 1u), std::max(size.height / kHalving, 1u)};
  }
  return bytes;
}

const std::uint8_t* pixel(const TranscodedLevel& level, std::uint32_t x, std::uint32_t y) {
  return level.bytes.data() + (std::size_t{y} * level.size.width + x) * kRgbaBytes;
}

// The file with its data format descriptor saying plain RGB: its header still passes, but the
// transcoder does not take it.
std::vector<std::uint8_t> not_basis_data(std::vector<std::uint8_t> bytes) {
  const std::size_t descriptor = bytes[kDescriptorOffsetAt] | (std::size_t{bytes[kDescriptorOffsetAt + 1]} << 8U);
  bytes[descriptor + kColorModelInDescriptor] = kRgbColorModel;
  return bytes;
}

bool reads(std::vector<std::uint8_t> bytes) { return read_ktx2_header(bytes.data(), bytes.size()).has_value(); }

std::vector<std::uint8_t> with_byte(std::vector<std::uint8_t> bytes, std::size_t at, std::uint8_t value) {
  bytes[at] = value;
  return bytes;
}

struct Ktx2Scene {
  std::filesystem::path folder = redgem::test::temp_root() / "redgem-ktx2-scene-test";
  Ktx2Scene() {
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    std::filesystem::copy_file(test::fixture("images/uastc_alpha.ktx2"), folder / "picture.ktx2");
    std::filesystem::copy_file(test::fixture("images/sniff.png"), folder / "fallback.png");
  }
  ~Ktx2Scene() { std::filesystem::remove_all(folder); }
  void write_picture(const std::vector<std::uint8_t>& bytes) const {
    std::ofstream file(folder / "picture.ktx2", std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  LoadResult load(const json& doc) const {
    const auto file = folder / "scene.gltf";
    std::ofstream(file) << doc.dump();
    return load_gltf_scene(file.string());
  }
};

json basisu_scene() {
  return {{"asset", {{"version", "2.0"}}},
          {"scene", 0},
          {"scenes", json::array({{{"nodes", {0}}}})},
          {"nodes", json::array({{{"name", "Root"}}})},
          {"extensionsUsed", {"KHR_texture_basisu"}},
          {"images", json::array({{{"uri", "fallback.png"}}, {{"uri", "picture.ktx2"}, {"mimeType", "image/ktx2"}}})},
          {"textures", json::array({{{"source", 0}, {"extensions", {{"KHR_texture_basisu", {{"source", 1}}}}}}})},
          {"materials", json::array({{{"pbrMetallicRoughness", {{"baseColorTexture", {{"index", 0}}}}}}})}};
}

}  // namespace

TEST_CASE("a KTX2 header tells the picture's size, levels and supercompression") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  const auto header = read_ktx2_header(opaque.data(), opaque.size());
  REQUIRE(header.has_value());
  CHECK(header->size.width == kOpaqueWidth);
  CHECK(header->size.height == kOpaqueHeight);
  CHECK(header->levels == kOpaqueLevels);
  CHECK(header->supercompression == Ktx2Supercompression::BasisLz);
  const auto alpha = ktx2_bytes(kAlphaFixture);
  const auto alpha_header = read_ktx2_header(alpha.data(), alpha.size());
  REQUIRE(alpha_header.has_value());
  CHECK(alpha_header->levels == kAlphaLevels);
  CHECK(alpha_header->supercompression == Ktx2Supercompression::Zstandard);
  CHECK(starts_as_ktx2(alpha.data(), alpha.size()));
}

TEST_CASE("KTX2 headers of what the engine does not draw, or that lie, are refused") {
  const auto good = ktx2_bytes(kOpaqueFixture);
  REQUIRE(reads(good));
  CHECK_FALSE(reads(with_byte(good, 0, 0)));
  CHECK_FALSE(reads(with_byte(good, kVkFormatAt, kSomeVkFormat)));
  CHECK_FALSE(reads(with_byte(good, kDepthAt, 1)));
  CHECK_FALSE(reads(with_byte(good, kLayerCountAt, kTwoLayers)));
  CHECK_FALSE(reads(with_byte(good, kFaceCountAt, kCubeFaces)));
  CHECK_FALSE(reads(with_byte(good, kLevelCountAt, kTooManyLevels)));
  CHECK_FALSE(reads(with_byte(good, kSupercompressionAt, kUnknownSupercompression)));
  CHECK_FALSE(reads(std::vector<std::uint8_t>(good.begin(), good.begin() + kLevelIndexAt)));
  CHECK_FALSE(reads(std::vector<std::uint8_t>(good.begin(), good.end() - 1)));  // its last level cut short
  CHECK_FALSE(reads(with_byte(good, kKeyValuesLengthTopAt, kAllBits)));         // its offset plus length wraps
  const auto zstandard = ktx2_bytes(kAlphaFixture);
  REQUIRE(reads(zstandard));
  CHECK_FALSE(reads(with_byte(zstandard, kFirstLevelUnpackedTopAt, kAllBits)));  // would unpack to exabytes
  CHECK_FALSE(read_ktx2_header(nullptr, 0).has_value());
  CHECK_FALSE(starts_as_ktx2(good.data(), kLevelIndexAt - 1));
}

TEST_CASE("the extensions a card lists pick the compressed format a picture is transcoded to") {
  const GpuTextureSupport desktop = support_from_extensions({"GL_EXT_texture_compression_s3tc"}, false);
  CHECK(best_block_format(desktop, false) == GpuBlockFormat::Bc1Rgb);
  CHECK(best_block_format(desktop, true) == GpuBlockFormat::Bc3Rgba);
  const GpuTextureSupport phone = support_from_extensions({"GL_KHR_texture_compression_astc_ldr"}, true);
  CHECK(phone.etc2);
  CHECK(best_block_format(phone, true) == GpuBlockFormat::Astc4x4Rgba);
  const GpuTextureSupport older_phone = support_from_extensions({}, true);
  CHECK(best_block_format(older_phone, false) == GpuBlockFormat::Etc1Rgb);
  CHECK(best_block_format(older_phone, true) == GpuBlockFormat::Etc2Rgba);
  CHECK(support_from_extensions({"GL_ARB_ES3_compatibility"}, false).etc2);
  const GpuTextureSupport none = support_from_extensions({"GL_ARB_texture_float"}, false);
  CHECK(best_block_format(none, true) == GpuBlockFormat::Rgba8);
  CHECK_FALSE(is_block_compressed(GpuBlockFormat::Rgba8));
  CHECK(is_block_compressed(GpuBlockFormat::Astc4x4Rgba));
}

TEST_CASE("ETC1S and UASTC pictures transcode every mipmap level to each format a card may take") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  const auto alpha = ktx2_bytes(kAlphaFixture);
  const GpuTextureSupport supports[] = {GpuTextureSupport{true, false, false}, GpuTextureSupport{false, true, false},
                                        GpuTextureSupport{false, false, true}, GpuTextureSupport{}};
  for (const GpuTextureSupport& support : supports) {
    const auto flat = transcode_ktx2(opaque.data(), opaque.size(), support);
    REQUIRE(flat.has_value());
    CHECK_FALSE(flat->has_alpha);
    CHECK(flat->format == best_block_format(support, false));
    check_levels(*flat, ImageSize{kOpaqueWidth, kOpaqueHeight}, kOpaqueLevels);
    const auto clear = transcode_ktx2(alpha.data(), alpha.size(), support);
    REQUIRE(clear.has_value());
    CHECK(clear->has_alpha);
    CHECK(clear->format == best_block_format(support, true));
    check_levels(*clear, ImageSize{kAlphaSide, kAlphaSide}, kAlphaLevels);
  }
}

TEST_CASE("the transcoder opens Basis data, and not a file whose header alone passes") {
  for (const char* name : {kOpaqueFixture, kAlphaFixture}) {
    const auto good = ktx2_bytes(name);
    CHECK(opens_ktx2(good.data(), good.size()));
    const auto other = not_basis_data(good);
    CHECK(reads(other));
    CHECK_FALSE(opens_ktx2(other.data(), other.size()));
    CHECK_FALSE(transcode_ktx2(other.data(), other.size(), GpuTextureSupport{}).has_value());
  }
}

TEST_CASE("a KTX2 picture opened once is kept for its upload, refused ones too") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  std::optional<OpenKtx2> slot;
  const OpenKtx2& opened = opened_ktx2(slot, opaque.data(), opaque.size());
  CHECK(opened.readable());
  // The same bytes again: the opening already kept, not a second one.
  CHECK(&opened_ktx2(slot, opaque.data(), opaque.size()) == &opened);
  // Transcoding and decoding from that opening give what opening afresh gives.
  const auto kept = transcode_ktx2(opened, GpuTextureSupport{});
  const auto fresh = transcode_ktx2(opaque.data(), opaque.size(), GpuTextureSupport{});
  REQUIRE(kept.has_value());
  REQUIRE(fresh.has_value());
  REQUIRE(kept->levels.size() == fresh->levels.size());
  for (std::size_t level = 0; level < kept->levels.size(); ++level)
    CHECK(kept->levels[level].bytes == fresh->levels[level].bytes);
  std::vector<std::uint8_t> pixels(std::size_t{kOpaqueWidth} * kOpaqueHeight * kRgbaBytes);
  CHECK(decode_ktx2_rgba_into(opened, pixels.data(), pixels.size()));
  CHECK(pixels.front() > kBright);  // the red top-left pixel
  // A copy of the picture, whose bytes live elsewhere, is opened on its own bytes.
  const std::vector<std::uint8_t> copied = opaque;
  const OpenKtx2& reopened = opened_ktx2(slot, copied.data(), copied.size());
  CHECK(reopened.readable());
  CHECK(transcode_ktx2(reopened, GpuTextureSupport{}).has_value());
  // A refusal is kept too, so the same picture is not opened again to be refused again.
  const auto other = not_basis_data(opaque);
  std::optional<OpenKtx2> refused_slot;
  const OpenKtx2& refused = opened_ktx2(refused_slot, other.data(), other.size());
  CHECK_FALSE(refused.readable());
  CHECK(&opened_ktx2(refused_slot, other.data(), other.size()) == &refused);
  CHECK_FALSE(transcode_ktx2(refused, GpuTextureSupport{}).has_value());
  CHECK_FALSE(decode_ktx2_rgba_into(refused, pixels.data(), pixels.size()));
}

TEST_CASE("a KTX2 picture decodes to RGBA8 pixels close to what was compressed") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  const auto flat = decode_ktx2_rgba(opaque.data(), opaque.size());
  REQUIRE(flat.has_value());
  REQUIRE(flat->bytes.size() == std::size_t{kOpaqueWidth} * kOpaqueHeight * kRgbaBytes);
  const std::uint8_t* left = pixel(*flat, 1, 1);
  const std::uint8_t* right = pixel(*flat, kOpaqueWidth - 2, kOpaqueHeight - 2);
  CHECK(left[0] > kBright);
  CHECK(left[2] < kDark);
  CHECK(right[0] < kDark);
  CHECK(right[2] > kBright);
  const auto alpha = ktx2_bytes(kAlphaFixture);
  const auto clear = decode_ktx2_rgba(alpha.data(), alpha.size());
  REQUIRE(clear.has_value());
  CHECK(pixel(*clear, 1, 1)[3] > kBright);
  CHECK(pixel(*clear, 1, kAlphaSide - 2)[3] < kDark);
  CHECK(pixel(*clear, 1, 1)[1] > kBright);
}

TEST_CASE("files that are not KTX2 pictures the engine reads are not transcoded") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  const std::vector<std::uint8_t> cut(opaque.begin(), opaque.begin() + kLevelIndexAt);
  CHECK_FALSE(transcode_ktx2(cut.data(), cut.size(), GpuTextureSupport{}).has_value());
  CHECK_FALSE(decode_ktx2_rgba(nullptr, 0).has_value());
  const auto png = read_file_up_to(test::fixture("images/sniff.png"), kMaxEncodedImageBytes);
  REQUIRE(png.has_value());
  CHECK_FALSE(decode_ktx2_rgba(png->data(), png->size()).has_value());
}

TEST_CASE("a KTX2 picture decodes into the caller's buffer only when it holds the whole picture") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  const std::size_t bytes = std::size_t{kOpaqueWidth} * kOpaqueHeight * kRgbaBytes;
  std::vector<std::uint8_t> output(bytes + 1, kCanary);
  CHECK_FALSE(decode_ktx2_rgba_into(opaque.data(), opaque.size(), output.data(), bytes - 1));
  CHECK(std::all_of(output.begin(), output.end(), [](std::uint8_t byte) { return byte == kCanary; }));
  CHECK_FALSE(decode_ktx2_rgba_into(opaque.data(), opaque.size(), nullptr, bytes));
  REQUIRE(decode_ktx2_rgba_into(opaque.data(), opaque.size(), output.data(), bytes));
  CHECK(output.back() == kCanary);
  CHECK(output.front() > kBright);  // the red top-left pixel
}

TEST_CASE("the editor carries KTX2 pictures in under their own mime type") {
  CHECK(glb_images::mime_type_of(ktx2_bytes(kAlphaFixture)) == "image/ktx2");
  CHECK(glb_images::mime_type_of(std::vector<std::uint8_t>(kLevelIndexAt, 0)).empty());
  // (by its identifier: also one the engine does not draw)
  CHECK(glb_images::mime_type_of(with_byte(ktx2_bytes(kAlphaFixture), kFaceCountAt, kCubeFaces)) == "image/ktx2");
}

TEST_CASE("a KTX2 picture counts toward a scene's decoded memory at its compressed size") {
  const auto opaque = ktx2_bytes(kOpaqueFixture);
  const std::uint64_t counted = gltf_budget::decoded_bytes({ImageData{opaque, ".ktx2"}});
  CHECK(counted == counted_bytes(ImageSize{kOpaqueWidth, kOpaqueHeight}, kOpaqueLevels));
  CHECK(counted < std::uint64_t{kOpaqueWidth} * kOpaqueHeight * kRgbaBytes);
  const auto alpha = ktx2_bytes(kAlphaFixture);
  CHECK(gltf_budget::decoded_bytes({ImageData{alpha, ".ktx2"}}) ==
        counted_bytes(ImageSize{kAlphaSide, kAlphaSide}, kAlphaLevels));
  // Without its mipmaps it goes up as RGBA8, and is counted so.
  const auto single = with_byte(opaque, kLevelCountAt, 1);
  REQUIRE(reads(single));
  CHECK(gltf_budget::decoded_bytes({ImageData{single, ".ktx2"}}) ==
        std::uint64_t{kOpaqueWidth} * kOpaqueHeight * kRgbaBytes);
}

TEST_CASE("glTF KHR_texture_basisu shows its KTX2 picture over the plain fallback") {
  Ktx2Scene scene;
  auto doc = basisu_scene();
  SUBCASE("with a mime type") {}
  SUBCASE("named by its file alone") { doc["images"][1].erase("mimeType"); }
  const auto loaded = scene.load(doc);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  REQUIRE(loaded.scene.materials.size() == 1);
  CHECK(loaded.scene.materials[0].base_color_image == kKtx2Image);
  REQUIRE(loaded.scene.images.size() == 2);
  CHECK(loaded.scene.images[1].file_extension == ".ktx2");
  CHECK(starts_as_ktx2(loaded.scene.images[1].encoded.data(), loaded.scene.images[1].encoded.size()));
  // The plain fallback is still listed, but marked unshown: it is not decoded, uploaded or
  // counted as decoded memory, so only the KTX2 picture counts.
  CHECK(loaded.scene.images[kFallbackImage].unshown_fallback);
  CHECK_FALSE(loaded.scene.images[kKtx2Image].unshown_fallback);
  CHECK_FALSE(loaded.scene.images[kFallbackImage].encoded.empty());
  CHECK(gltf_budget::decoded_bytes(loaded.scene.images) ==
        counted_bytes(ImageSize{kAlphaSide, kAlphaSide}, kAlphaLevels));
  std::vector<ImageData> both = loaded.scene.images;
  both[kFallbackImage].unshown_fallback = false;
  CHECK(gltf_budget::decoded_bytes(both) > gltf_budget::decoded_bytes(loaded.scene.images));
}

TEST_CASE("a plain fallback another material shows is not left unshown") {
  Ktx2Scene scene;
  auto doc = basisu_scene();
  doc["textures"].push_back({{"source", kFallbackImage}});
  doc["materials"].push_back({{"pbrMetallicRoughness", {{"baseColorTexture", {{"index", 1}}}}}});
  const auto loaded = scene.load(doc);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  REQUIRE(loaded.scene.materials.size() == 2);
  CHECK(loaded.scene.materials[0].base_color_image == kKtx2Image);
  CHECK(loaded.scene.materials[1].base_color_image == kFallbackImage);
  CHECK_FALSE(loaded.scene.images[kFallbackImage].unshown_fallback);
}

TEST_CASE("a KTX2 picture the engine cannot read leaves the texture its fallback, when it has one") {
  Ktx2Scene scene;
  auto broken = ktx2_bytes(kAlphaFixture);
  auto doc = basisu_scene();
  int shown = kFallbackImage;
  // Each refusal is tried with and without a fallback: the choices are nested, since doctest runs
  // one sibling subcase per pass.
  const auto choose_fallback = [&doc, &shown] {
    SUBCASE("with a plain fallback") {}
    SUBCASE("with nothing else to show") {
      doc["textures"][0].erase("source");
      shown = kKtx2Image;
    }
  };
  SUBCASE("refused by its header") {
    broken[kFaceCountAt] = kCubeFaces;
    choose_fallback();
  }
  SUBCASE("refused by the transcoder") {
    broken = not_basis_data(broken);
    choose_fallback();
  }
  scene.write_picture(broken);
  const auto loaded = scene.load(doc);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  REQUIRE(loaded.scene.materials.size() == 1);
  CHECK(loaded.scene.materials[0].base_color_image == shown);
  // The fallback is what shows (or there is none): it is not marked unshown, so it is decoded,
  // uploaded and counted as before.
  REQUIRE(loaded.scene.images.size() == 2);
  CHECK_FALSE(loaded.scene.images[kFallbackImage].unshown_fallback);
  if (shown == kFallbackImage) CHECK(gltf_budget::decoded_bytes(loaded.scene.images) > 0);
}
