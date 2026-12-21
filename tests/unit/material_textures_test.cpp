#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include "editor/document/material_textures.hpp"

using namespace redgem;
using namespace redgem::material_textures;
using Json = nlohmann::json;

namespace {

constexpr float kBumpy = 0.5f;                // the normal map's scale in the document below
constexpr int kKtx2Image = 2;                 // the picture the KTX2 case adds after the document's two
constexpr std::size_t kCoatPictures = 3;      // factor, roughness, normal
constexpr std::size_t kSpecularPictures = 2;  // strength, color
constexpr std::size_t kMaskPictures = 2;      // the skin mask, the translucency map
constexpr int kSkinMaskImage = 12;
constexpr int kTranslucencyImage = 13;
constexpr int kCoatNormalImage = 9;
constexpr int kSpecularColorImage = 11;

// Two pictures (the second a WebP one), a texture showing the first, and a material using it.
Json document() {
  return Json::parse(R"({
    "images": [{"bufferView": 0, "mimeType": "image/png"}, {"bufferView": 1, "mimeType": "image/webp"}],
    "textures": [{"source": 0}],
    "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0, "texCoord": 1}},
                   "normalTexture": {"index": 0, "scale": 0.5}}]
  })");
}

}  // namespace

TEST_CASE("every slot of a material description is reached, and its coat's, specular and mask pictures count too") {
  MaterialDesc material;
  int number = 0;
  for (const Slot slot : kSlots) image_in(material, slot) = number++;
  CHECK(material.base_color_image == 0);
  CHECK(material.metallic_roughness_image == 1);
  CHECK(material.normal_image == 2);
  CHECK(material.occlusion_image == 3);
  CHECK(material.emissive_image == 4);
  material.clearcoat.normal_image = kCoatNormalImage;
  material.specular.color_image = kSpecularColorImage;
  material.skin_mask_image = kSkinMaskImage;
  material.translucency_image = kTranslucencyImage;
  const std::vector<int> images = images_of(material);
  CHECK(images.size() == kSlots.size() + kCoatPictures + kSpecularPictures + kMaskPictures);
  CHECK(images[kSlots.size() + kCoatPictures - 1] == kCoatNormalImage);
  CHECK(images[kSlots.size() + kCoatPictures + kSpecularPictures - 1] == kSpecularColorImage);
  CHECK(images[images.size() - 2] == kSkinMaskImage);
  CHECK(images.back() == kTranslucencyImage);
}

TEST_CASE("a material's slots are read through its textures, the WebP picture first") {
  Json doc = document();
  CHECK(slot_image(doc, doc["materials"][0], Slot::BaseColor) == 0);
  CHECK(slot_image(doc, doc["materials"][0], Slot::Normal) == 0);
  CHECK(slot_image(doc, doc["materials"][0], Slot::Emissive) == kNoIndex);
  doc["textures"][0]["extensions"]["EXT_texture_webp"]["source"] = 1;
  CHECK(image_of_texture(doc, 0) == 1);
  CHECK(image_of_texture(doc, 5) == kNoIndex);
}

TEST_CASE("a texture showing a picture is found, or made") {
  Json doc = document();
  CHECK(texture_showing(doc, 0) == 0);
  CHECK(doc["textures"].size() == 1);
  // A WebP picture is shown through the extension that carries it, which the file then names.
  CHECK(texture_showing(doc, 1) == 1);
  CHECK(doc["textures"][1]["extensions"]["EXT_texture_webp"]["source"] == 1);
  CHECK(doc["extensionsUsed"] == Json::array({"EXT_texture_webp"}));
  CHECK(texture_showing(doc, 1) == 1);  // and found the next time
}

TEST_CASE("writing a material's slots changes only the ones whose picture changed") {
  Json doc = document();
  Json& material = doc["materials"][0];
  MaterialDesc desc;
  desc.base_color_image = 0;  // as it was: its texture coordinates stay
  desc.normal_image = 1;      // another picture: the slot keeps its scale
  desc.emissive_image = 0;    // a new slot
  write_slots(doc, material, desc);
  CHECK(material["pbrMetallicRoughness"]["baseColorTexture"] == Json({{"index", 0}, {"texCoord", 1}}));
  CHECK(slot_image(doc, material, Slot::Normal) == 1);
  CHECK(material["normalTexture"]["scale"] == kBumpy);
  CHECK(slot_image(doc, material, Slot::Emissive) == 0);
  CHECK(material["emissiveTexture"]["index"] == 0);

  desc.normal_image = kNoIndex;  // taken away
  write_slots(doc, material, desc);
  CHECK_FALSE(material.contains("normalTexture"));
  CHECK_FALSE(material.contains("occlusionTexture"));
}

TEST_CASE("a texture with a sampler of its own is not borrowed for another material") {
  Json doc = document();
  doc["samplers"] = Json::array({{{"magFilter", 9728}}});  // nearest: the first texture's own look
  doc["textures"][0]["sampler"] = 0;
  CHECK(texture_showing(doc, 0) == 1);
  CHECK_FALSE(doc["textures"][1].contains("sampler"));
  doc["samplers"][0] = Json::object();  // a sampler that says nothing samples the default way
  CHECK(texture_showing(doc, 0) == 0);
}

TEST_CASE("a WebP texture is required to read the file, and forgotten once none is left") {
  Json doc = document();
  texture_showing(doc, 1);
  CHECK(doc["extensionsRequired"] == Json::array({"EXT_texture_webp"}));
  forget_unused_texture_extensions(doc);  // a texture still shows it
  CHECK(doc.contains("extensionsUsed"));
  doc["textures"].erase(1);
  forget_unused_texture_extensions(doc);
  CHECK_FALSE(doc.contains("extensionsUsed"));
  CHECK_FALSE(doc.contains("extensionsRequired"));
}

TEST_CASE("slots are written into a material whose metallic-roughness part is not an object") {
  Json doc = document();
  Json material = {{"pbrMetallicRoughness", nullptr}};
  MaterialDesc desc;
  desc.base_color_image = 0;
  write_slots(doc, material, desc);
  CHECK(slot_image(doc, material, Slot::BaseColor) == 0);
  material["pbrMetallicRoughness"] = 5;
  desc.base_color_image = kNoIndex;
  write_slots(doc, material, desc);  // nothing to take out, nothing thrown
  CHECK(slot_image(doc, material, Slot::BaseColor) == kNoIndex);
}

TEST_CASE("a KTX2 picture is shown through KHR_texture_basisu, and its texture is found by any of its pictures") {
  Json doc = document();
  doc["images"].push_back({{"bufferView", kKtx2Image}, {"mimeType", "image/ktx2"}});
  CHECK(texture_showing(doc, kKtx2Image) == 1);
  CHECK(doc["textures"][1] == Json::parse(R"({"extensions": {"KHR_texture_basisu": {"source": 2}}})"));
  CHECK(doc["extensionsRequired"] == Json::array({"KHR_texture_basisu"}));
  // A texture with a KTX2 picture and a PNG fallback is the texture of either.
  doc["textures"][0]["extensions"]["KHR_texture_basisu"]["source"] = kKtx2Image;
  CHECK(texture_showing(doc, 0) == 0);
  CHECK(texture_showing(doc, kKtx2Image) == 0);
  CHECK(doc["textures"].size() == 2);
}

TEST_CASE("a KTX2 texture's extension is forgotten once no texture shows a KTX2 picture") {
  Json doc = document();
  doc["images"].push_back({{"bufferView", kKtx2Image}, {"mimeType", "image/ktx2"}});
  texture_showing(doc, kKtx2Image);
  forget_unused_texture_extensions(doc);  // a texture still shows it
  CHECK(doc["extensionsRequired"] == Json::array({"KHR_texture_basisu"}));
  doc["textures"].erase(1);
  forget_unused_texture_extensions(doc);
  CHECK_FALSE(doc.contains("extensionsUsed"));
  CHECK_FALSE(doc.contains("extensionsRequired"));
}

TEST_CASE("a WebP texture is not borrowed for its plain picture, which it never shows") {
  Json doc = document();
  doc["textures"][0]["extensions"]["EXT_texture_webp"]["source"] = 1;
  CHECK(texture_showing(doc, 1) == 0);
  CHECK(texture_showing(doc, 0) == 1);  // a texture of its own, which shows it
  CHECK(image_of_texture(doc, 1) == 0);
}
