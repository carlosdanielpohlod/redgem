#include "scene/animation/character_parts.hpp"

namespace redgem {
namespace {

// The copy of `original` inside the copy `character` is the root of.
ObjectId copy_inside(const Scene& scene, ObjectId original, ObjectId character) {
  for (const ObjectId copy : scene.copies_of(original)) {
    if (scene.at(copy).copy_root == character) return copy;
  }
  return kNoObject;
}

}  // namespace

bool descends_from(const Scene& scene, ObjectId object, ObjectId ancestor) {
  for (ObjectId walk = scene.at(object).parent; walk != kNoObject; walk = scene.at(walk).parent) {
    if (walk == ancestor) return true;
  }
  return false;
}

ObjectId shown_as(const Scene& scene, ObjectId original, ObjectId character) {
  if (scene.at(character).copy_root != kNoObject) return copy_inside(scene, original, character);
  return scene.is_alive(original) ? original : kNoObject;
}

bool part_of(const Scene& scene, ObjectId object, ObjectId character) {
  return object != kNoObject && (object == character || descends_from(scene, object, character));
}

}  // namespace redgem
