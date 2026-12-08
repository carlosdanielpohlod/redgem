#pragma once

// Grass blades shaped by the vertex shader (scene/blade_look.hpp): a blade mesh's vertices hold
// their blade's number, how far along it they are and their side (scene/blade_mesh.hpp). Each
// blade's root, turn, length, lean, curl and picture come from a hash of its copy's place and its
// number, the same in every pass and every frame, so the shadow maps, the motion pass and the
// picture all see the same blade. A blade bends at a steady rate along its length (an arc), and
// narrows to a point. Its picture is one blade of its material's own picture (bladeColumns: where
// a blade of it runs, found when the mesh was put on the card, render/blade_columns.hpp).
// A mesh of cards (bladeCards) draws flat cards in place of blades: each shows a cell of its
// picture, an atlas, and grows whole, not only wider, as its level thins.

#include <string>

#include "render/blade_columns.hpp"
#include "render/material_alpha.hpp"

namespace redgem::shaders {

// A blade's alpha, times its picture's (BLADE_SOLID): so far over 1 that a blade's picture,
// thinned out far off, is never cut out, and still under the alpha a pass leaves out as too opaque.
inline constexpr int kBladeCeiling = static_cast<int>(render_math::kNoCeiling);
static_assert(static_cast<float>(kBladeCeiling) == render_math::kNoCeiling, "the ceiling is written as a whole number");

inline constexpr const char* kGrassBlades = R"GLSL(
uniform float bladeCount;    // how many blades the mesh has: 0, it is not of blades
uniform float bladeSegments; // how many segments each has
uniform vec4 bladeShape;     // the roots' radius, the shortest and longest blade, the width at the root
uniform vec4 bladeBend;      // the most tilt and curl (radians), the color at the root, how much wider
// Where its blades thin out toward the next level: from and to (meters; negative, a switch between
// levels, judged as the pass judges them), the share of them kept at the end, and the next level's
// segments (0: none; at the field's end, none kept).
uniform vec4 bladeLevels;
// Tufts: how many a patch has (0: its blades stand anywhere in it), how far from a tuft's middle
// its blades stand, how far more they lean out at its edge (radians), how much tufts' heights differ.
uniform vec4 bladeTufts;
// Seed stems: the share of blades that are, how much of a stem its head is, how wide the head is
// (meters), how much longer stems are than blades.
uniform vec4 bladeStems;
// Tones: the share of blades dry, how bright a tuft's heart is at its root, how much blades'
// brightness differs, and the most of a green blade's length that is dry at its tip.
uniform vec4 bladeTones;
// Seed heads' branches: how many spikelets a stem has (0: none; each takes a blade after it), how
// long (a share of its stem's length), how far they splay from upright (radians), and nothing.
uniform vec4 bladeHeads;
uniform vec3 bladeHeadTint;
uniform vec3 bladeDryTint;
uniform vec3 bladeColumns[MAX_BLADE_COLUMNS];  // a picture's blades: u, v at the tip, v at the root
uniform float bladeColumnCount;
// Cards in place of blades: the picture's columns and rows of cells (0 columns: blades), how wide a
// card is for its length, and the least it leans (radians; bladeBend.x the most).
uniform vec4 bladeCards;
// Cards: whether they stand crossed in pairs, and whether each cell has a look of its own (held in
// bladeColumns, one a cell: the share of cards up to it, and the least and most it leans).
uniform vec2 bladeCardLooks;

const float BLADE_TAU = 6.2831853;
const float BLADE_LEAST_CURL = 1e-3; // radians: straighter blades are bent this little
const float BLADE_PLACE_STEP = 100.0;  // a copy's place is hashed to the centimeter
const float BLADE_LEAST_CURL_SHARE = 0.1;
const float BLADE_CURL_SPREAD = 0.7;   // below 1: most blades curl more than half the most
const float BLADE_TAPER = 0.5;         // how a blade's width falls toward its tip
const float BLADE_SHADE_RISE = 0.8;    // how its color rises from the root's
const float BLADE_TIP_SPREAD = 7.31;   // spreads a share of 0..1 over 0..1 again, as another draw
const float BLADE_UNIT = 1.0 / 16777216.0;
const float BLADE_SOLID = BLADE_CEILING * 0.95;  // just under the alpha left out as too opaque
const float BLADE_STEM_WIDTH = 0.35;   // of a blade's width, a seed stem's
const float BLADE_STEM_LEAN = 0.3;     // of a blade's lean and curl, a stem's: it stands nearly upright
const float BLADE_EDGE_SIZE = 0.75;    // of its middle blades' length, a tuft's outer ones'
const float BLADE_TUFTS = 4096.0;      // tufts are numbered past every blade
const float BLADE_HEAD_EDGE = 1e-4;    // (a vertex at the head's foot is in the head)
const float BLADE_OWN_FACING = 0.35;   // how much a tuft's blade keeps its own facing, leaning out of it
const float BLADE_MOST_TILT = 1.4;     // radians: a tuft's edge blade leans no lower, nor into the ground
const float BLADE_SPIKELET_DROOP = 0.6;  // of its splay, how much more a spikelet curls by its tip
const float BLADE_TOP_SPIKELET = 0.5;    // of the lowest spikelet's length, the highest's
const float BLADE_GROUPS = 8192.0;       // stem groups are numbered past every blade and tuft
const float BLADE_NEVER = 0.0;           // a stem chance: never one
const float BLADE_ALWAYS = 2.0;          // a stem chance: always one
const float BLADE_KEPT = 1.0;            // a blade copy is all kept: its blades thin out themselves
const float BLADE_COPY = 1.0;            // fragCopy.w of a blade copy
const float CARD_SOLID = 1.0;            // a card's alpha, times its cell's: its cut-out edges as drawn
const float CARD_LEAST_CURL_SHARE = 0.3; // of the most curl, the least a card curls
const float CARD_INSET = 0.01;           // of a cell, kept off each side: no neighbor's texels filter in
const float CARD_STANDING = 0.7854;      // radians from upright: a card leaning less stands (crossed, it has a second)
const float BLADE_HALF_STEP = 0.25;      // (half of a card's number rounded down: pairs 0-1, 2-3, ...)

struct Blade {
  vec3 position;
  vec3 normal;
  vec2 uv;
  vec3 color;
  vec2 across;  // meters from its middle line toward its side (signed), and to the side: its half width there
};
const vec2 NOT_ACROSS = vec2(0.0);  // (a vertex not of a blade)

// What a blade is, from its hash: where it stands and which way it faces, how long it is, how it
// leans and curls, and which blade of the picture it shows.
struct BladeForm {
  vec2 root;
  float rise;       // how high its root stands: a spikelet's, on its stem's head
  vec3 facing;
  vec3 across;
  float size;
  float tilt;
  float curl;
  float halfWidth;  // at the root
  vec3 picture;
  float stem;       // 1: a seed stem, with a head
  vec3 tint;        // its own color: dry or green, brighter or darker
  float rootShade;  // its color at the root: darker in a tuft's heart
  float dryTip;     // the share of its length dry at its tip (0: none, or the whole blade is dry)
};

bool drawsCards() { return bladeCards.x > 0.5; }
bool crossedCards() { return bladeCardLooks.x > 0.5; }
bool cellLooks() { return bladeCardLooks.y > 0.5; }

uint bladeMix(uint x) {
  x ^= x >> 16u;
  x *= 0x7feb352du;
  x ^= x >> 15u;
  x *= 0x846ca68bu;
  x ^= x >> 16u;
  return x;
}

// From 0 up to 1, the next of a blade's numbers.
float bladeRandom(inout uint state) {
  state = bladeMix(state + 0x9e3779b9u);
  return float(state >> 8u) * BLADE_UNIT;
}

uint bladeSeed(vec2 origin, float blade) {
  ivec2 cell = ivec2(floor(origin * BLADE_PLACE_STEP));
  return bladeMix(uint(cell.x) * 73856093u ^ uint(cell.y) * 19349663u ^ uint(blade + 0.5) * 83492791u);
}

// A point `reach` of the way out to `radius` from the middle, `around` of a turn round it.
vec2 bladeSpot(float radius, float reach, float around) {
  return radius * sqrt(reach) * vec2(cos(BLADE_TAU * around), sin(BLADE_TAU * around));
}

// The blade stands in a tuft (when the patch has them): around the tuft's middle, leaning out from
// it more the farther out it stands, shorter there, and darker at its root toward the heart. The
// tuft's own height is its own.
void bladeInTuft(inout BladeForm form, inout uint state, vec2 origin) {
  float tuft = floor(bladeRandom(state) * bladeTufts.x);
  uint tuftState = bladeSeed(origin, BLADE_TUFTS + tuft);
  vec2 middle = bladeSpot(bladeShape.x, bladeRandom(tuftState), bladeRandom(tuftState));
  float height = mix(1.0 - bladeTufts.w, 1.0, bladeRandom(tuftState));
  vec2 offset = bladeSpot(bladeTufts.y, bladeRandom(state), bladeRandom(state));
  float edge = bladeTufts.y > 0.0 ? length(offset) / bladeTufts.y : 0.0;
  form.root = middle + offset;
  vec2 away = edge > 0.0 ? normalize(offset) : vec2(form.facing.x, form.facing.z);
  form.facing = normalize(vec3(away.x, 0.0, away.y) + BLADE_OWN_FACING * form.facing);
  form.across = vec3(-form.facing.z, 0.0, form.facing.x);
  form.tilt = min(form.tilt + bladeTufts.z * edge, BLADE_MOST_TILT);
  form.size *= height * mix(1.0, BLADE_EDGE_SIZE, edge);
  form.rootShade *= mix(bladeTones.y, 1.0, edge);
}

// A seed stem: thinner, longer, nearly upright, its head tinted.
void bladeAsStem(inout BladeForm form) {
  form.stem = 1.0;
  form.halfWidth *= BLADE_STEM_WIDTH;
  form.size *= bladeStems.w;
  form.tilt *= BLADE_STEM_LEAN;
  form.curl = max(form.curl * BLADE_STEM_LEAN, BLADE_LEAST_CURL);
}

// The blade's own form; a seed stem when its hash falls under `stemChance`.
BladeForm bladeOwnForm(float blade, vec2 origin, float stemChance) {
  uint state = bladeSeed(origin, blade);
  float reach = bladeRandom(state);
  float around = bladeRandom(state);
  float yaw = BLADE_TAU * bladeRandom(state);
  BladeForm form;
  form.root = bladeSpot(bladeShape.x, reach, around);
  form.rise = 0.0;
  form.facing = vec3(cos(yaw), 0.0, sin(yaw));
  form.across = vec3(-form.facing.z, 0.0, form.facing.x);
  form.size = mix(bladeShape.y, bladeShape.z, bladeRandom(state));
  form.tilt = bladeBend.x * bladeRandom(state);
  form.curl = max(bladeBend.y * pow(mix(BLADE_LEAST_CURL_SHARE, 1.0, bladeRandom(state)), BLADE_CURL_SPREAD),
                  BLADE_LEAST_CURL);
  form.picture = bladeColumns[int(min(floor(bladeRandom(state) * bladeColumnCount), bladeColumnCount - 1.0))];
  form.halfWidth = 0.5 * bladeShape.w * bladeBend.w;
  form.stem = 0.0;
  form.rootShade = bladeBend.z;
  float dry = bladeRandom(state);
  float bright = 1.0 + bladeTones.z * (2.0 * bladeRandom(state) - 1.0);
  bool dried = dry < bladeTones.x;
  form.tint = (dried ? bladeDryTint : vec3(1.0)) * bright;
  // (its own share from the draw that chose it green, spread over 0..1 again: no draw of its own,
  // so that blades without dry tips keep every other choice)
  form.dryTip = dried ? 0.0 : bladeTones.w * fract(dry * BLADE_TIP_SPREAD);
  if (bladeTufts.x > 0.5) bladeInTuft(form, state, origin);
  if (bladeRandom(state) < stemChance) bladeAsStem(form);
  return form;
}

// How far out (x) and up (y) a blade `size` long has come at `t` of its length, leaning `tilt`
// from upright at its root and bending `curl` more by its tip at a steady rate.
vec2 bladeArc(float size, float tilt, float curl, float t) {
  float bend = tilt + curl * t;
  return size / curl * vec2(cos(tilt) - cos(bend), sin(bend) - sin(tilt));
}

// The `nth` (from 1) spikelet of `stem`'s head, from the spikelet blade's own hash: it springs
// from a point along the head as drawn (its last segment, a straight one, the same in every level
// of two segments or more), the higher ones shorter, splays out from upright any way round and
// droops a little by its tip, as thin as the head and of its color.
BladeForm bladeSpikelet(BladeForm stem, float nth, float blade, vec2 origin) {
  uint state = bladeSeed(origin, blade);
  float up = (nth - 1.0 + bladeRandom(state)) / bladeHeads.x;
  float yaw = BLADE_TAU * bladeRandom(state);
  vec2 foot = bladeArc(stem.size, stem.tilt, stem.curl, 1.0 - bladeStems.y);
  vec2 spine = mix(foot, bladeArc(stem.size, stem.tilt, stem.curl, 1.0), up);
  BladeForm form = stem;
  form.root = stem.root + vec2(stem.facing.x, stem.facing.z) * spine.x;
  form.rise = spine.y;
  form.facing = vec3(cos(yaw), 0.0, sin(yaw));
  form.across = vec3(-form.facing.z, 0.0, form.facing.x);
  form.size = stem.size * bladeHeads.y * mix(1.0, BLADE_TOP_SPIKELET, up);
  form.tilt = bladeHeads.z;
  form.curl = max(bladeHeads.z * BLADE_SPIKELET_DROOP, BLADE_LEAST_CURL);
  form.halfWidth = 0.5 * bladeStems.z * bladeBend.w;
  form.stem = 0.0;
  form.tint = stem.tint * bladeHeadTint;
  form.rootShade = 1.0;
  form.dryTip = 0.0;
  return form;
}

// The cell a card shows, `pick` (0 up to 1) of the way through them: each as often as the others,
// or as often as its own look's share says.
int cardCellNumber(float pick) {
  int cells = int(bladeCards.x + 0.5) * int(bladeCards.y + 0.5);
  if (!cellLooks()) return min(int(pick * float(cells)), cells - 1);
  for (int cell = 0; cell < cells - 1; ++cell) {
    if (pick < bladeColumns[cell].x) return cell;
  }
  return cells - 1;
}

// The cell numbered `cell` of the picture: its left u, v at its top (the card's tip) and v at its
// bottom (its root).
vec3 cardCell(int cell) {
  int columns = int(bladeCards.x + 0.5);
  float row = float(cell / columns);  // (in whole numbers: no cell slips into the next row)
  float column = float(cell - (cell / columns) * columns);
  return vec3(column / bladeCards.x, row / bladeCards.y, (row + 1.0) / bladeCards.y);
}

// How far a card showing `cell` leans, `share` of the way from the least to the most: its cell's
// own, or the look's.
float cardTilt(int cell, float share) {
  vec2 span = cellLooks() ? bladeColumns[cell].yz : vec2(bladeCards.w, bladeBend.x);
  return mix(span.x, span.y, share);
}

// How a card curls, from its hash: some of the most curl, the way it says (no less than the least).
float cardCurl(inout uint state) {
  float curl = bladeBend.y * mix(CARD_LEAST_CURL_SHARE, 1.0, bladeRandom(state));
  return abs(curl) < BLADE_LEAST_CURL ? BLADE_LEAST_CURL : curl;
}

// A card's form, from its hash: where it stands and faces, how long it is (as wide as bladeCards
// says), how it leans and curls, its cell of the picture, and its tone (dry or not, brighter or darker).
BladeForm cardForm(float card, vec2 origin) {
  uint state = bladeSeed(origin, card);
  float reach = bladeRandom(state);
  float around = bladeRandom(state);
  float yaw = BLADE_TAU * bladeRandom(state);
  BladeForm form;
  form.root = bladeSpot(bladeShape.x, reach, around);
  form.rise = 0.0;
  form.facing = vec3(cos(yaw), 0.0, sin(yaw));
  form.across = vec3(-form.facing.z, 0.0, form.facing.x);
  form.size = mix(bladeShape.y, bladeShape.z, bladeRandom(state)) * bladeBend.w;
  float lean = bladeRandom(state);
  form.curl = cardCurl(state);
  int cell = cardCellNumber(bladeRandom(state));
  form.picture = cardCell(cell);
  form.tilt = cardTilt(cell, lean);
  form.halfWidth = 0.5 * bladeCards.z * form.size;
  form.stem = 0.0;
  form.rootShade = bladeBend.z;
  float bright = 1.0 + bladeTones.z * (2.0 * bladeRandom(state) - 1.0);
  form.tint = (bladeRandom(state) < bladeTones.x ? bladeDryTint : vec3(1.0)) * bright;
  form.dryTip = 0.0;
  return form;
}

// A crossed card's form: the pair's first card's, the second turned a right angle about its root.
// A card lying down has no second: turned, it would lie over the first (it is drawn as nothing).
BladeForm crossedCardForm(float card, vec2 origin) {
  float pair = floor(card * 0.5 + BLADE_HALF_STEP);
  BladeForm form = cardForm(pair, origin);
  if (card - pair * 2.0 < 0.5) return form;
  if (form.tilt > CARD_STANDING) form.size = 0.0;
  vec3 facing = form.facing;
  form.facing = form.across;
  form.across = -facing;
  return form;
}

// The blade's form. With spikelets, blades stand in groups, a `stems` share of them (by the group's
// own hash) a seed stem and its head's spikelets; the others are blades of their own.
BladeForm bladeForm(float blade, vec2 origin) {
  if (drawsCards()) return crossedCards() ? crossedCardForm(blade, origin) : cardForm(blade, origin);
  if (bladeHeads.x < 0.5) return bladeOwnForm(blade, origin, bladeStems.x);
  int group = int(bladeHeads.x + 0.5) + 1;
  float first = float(int(blade + 0.5) / group * group);  // (in whole numbers: no group's blade slips to the one before)
  uint groupState = bladeSeed(origin, BLADE_GROUPS + first);
  if (bladeRandom(groupState) >= bladeStems.x) return bladeOwnForm(blade, origin, BLADE_NEVER);
  BladeForm stem = bladeOwnForm(first, origin, BLADE_ALWAYS);
  return blade < first + 0.5 ? stem : bladeSpikelet(stem, blade - first, blade, origin);
}

// Whether `t` along a stem is in its head.
// How dry a blade is at `t` of its length: from none where its dry tip starts to all at the tip.
float bladeTipDryness(BladeForm form, float t) {
  if (form.dryTip <= 0.0) return 0.0;
  return smoothstep(1.0 - form.dryTip, 1.0, t);
}

bool inHead(BladeForm form, float t) { return form.stem > 0.5 && t >= 1.0 - bladeStems.y - BLADE_HEAD_EDGE; }

// How far along the blade its vertex `s` (of its `segments`) stands: a stem's last segment is its
// head, its others share the rest, so its head is the same in every level.
float bladeAlong(BladeForm form, float s, float segments) {
  if (form.stem < 0.5 || segments < 2.0) return s;
  float foot = (segments - 1.0) / segments;
  float stalk = 1.0 - bladeStems.y;
  return s <= foot ? s / foot * stalk : stalk + (s - foot) * segments * bladeStems.y;
}

// How wide a blade is `t` along it: narrowing to its point; a stem thin, then its head as wide as
// it is, narrowing to its own point. A card does not narrow.
float bladeHalfWidth(BladeForm form, float t) {
  if (drawsCards()) return form.halfWidth;
  if (!inHead(form, t)) return form.halfWidth * pow(1.0 - t, BLADE_TAPER);
  float head = max(bladeStems.y, BLADE_HEAD_EDGE);
  return 0.5 * bladeStems.z * bladeBend.w * clamp((1.0 - t) / head, 0.0, 1.0);
}

// Where a card's point `t` along it on `side` is in its cell of the picture, CARD_INSET in from its
// sides.
vec2 cardUv(BladeForm form, float t, float side) {
  vec2 inset = CARD_INSET / bladeCards.xy;
  float across = mix(inset.x, 1.0 / bladeCards.x - inset.x, 0.5 + 0.5 * side);
  return vec2(form.picture.x + across, mix(form.picture.z - inset.y, form.picture.y + inset.y, t));
}

// The blade's point `t` along it on `side`, `grown` of its size and `widened` its width (a card's
// whole size: it grows longer as much as wider).
Blade bladePoint(BladeForm form, float t, float side, float grown, float widened) {
  float lengthened = drawsCards() ? widened : 1.0;
  vec2 spine = bladeArc(form.size * grown * lengthened, form.tilt, form.curl, t);
  float bend = form.tilt + form.curl * t;
  float halfWidth = bladeHalfWidth(form, t) * grown * widened;
  bool card = drawsCards();
  Blade blade;
  blade.position = vec3(form.root.x, form.rise + spine.y, form.root.y) + form.facing * spine.x +
                   form.across * (halfWidth * side);
  blade.normal = cross(form.across, form.facing * sin(bend) + vec3(0.0, cos(bend), 0.0));
  blade.uv = card ? cardUv(form, t, side) : vec2(form.picture.x, mix(form.picture.z, form.picture.y, t));
  // (a card's sides are no edges: its picture's cut-out is, as any cut-out's)
  blade.across = card ? NOT_ACROSS : vec2(halfWidth * side, halfWidth);
  blade.color = form.tint * mix(form.rootShade, 1.0, pow(t, BLADE_SHADE_RISE)) *
                (inHead(form, t) ? bladeHeadTint : mix(vec3(1.0), bladeDryTint, bladeTipDryness(form, t)));
  return blade;
}

Blade bladeBetween(Blade one, Blade other, float share) {
  return Blade(mix(one.position, other.position, share), mix(one.normal, other.normal, share),
               mix(one.uv, other.uv, share), mix(one.color, other.color, share), mix(one.across, other.across, share));
}

// How far the copy standing at `origin` has gone toward the next level (0 to 1), seen from `eye`.
float bladeThinning(vec3 origin, vec3 eye) {
  float from = abs(bladeLevels.x);
  float to = abs(bladeLevels.y);
  if (to <= from) return 0.0;
  float distance = length(origin - eye);
  float judged = bladeLevels.y < 0.0 && levelScale > 0.0 ? distance * levelScale : distance;
  return clamp((judged - from) / (to - from), 0.0, 1.0);
}

// The vertex `s` as the next level, with fewer segments, has it: on the straight line between its
// two nearest vertices.
Blade bladeCoarse(BladeForm form, float s, float side, float grown, float widened, float segments) {
  float before = min(floor(s * segments), segments - 1.0) / segments;
  float after = before + 1.0 / segments;
  float share = (s - before) * segments;
  Blade one = bladePoint(form, bladeAlong(form, before, segments), side, grown, widened);
  return bladeBetween(one, bladePoint(form, bladeAlong(form, after, segments), side, grown, widened), share);
}

// The blade vertex `encoded` (its blade, how far along it, its side) of the copy standing at
// `origin`, thinned `thinning` of the way. Toward the next level the blades it leaves out shrink
// away one by one, last first, the others widen to cover as much, and the vertices it does not
// have slide onto its segments: at the switch this level is drawn as the next one.
Blade bladeThinned(vec3 encoded, vec3 origin, float thinning) {
  BladeForm form = bladeForm(encoded.x, origin.xz);
  float kept = mix(1.0, bladeLevels.z, thinning) * bladeCount;
  float grown = clamp(kept - encoded.x, 0.0, 1.0);
  float widened = bladeLevels.z > 0.0 ? mix(1.0, inversesqrt(bladeLevels.z), thinning) : 1.0;
  Blade blade = bladePoint(form, bladeAlong(form, encoded.y, bladeSegments), encoded.z, grown, widened);
  float next = bladeLevels.w;
  if (next > 0.0 && next < bladeSegments)
    blade = bladeBetween(blade, bladeCoarse(form, encoded.y, encoded.z, grown, widened, next), thinning);
  blade.normal = normalize(blade.normal);
  return blade;
}

// The blade vertex `encoded` of the copy standing at `origin`, as seen from the camera now.
Blade bladeAt(vec3 encoded, vec3 origin) { return bladeThinned(encoded, origin, bladeThinning(origin, viewPos)); }

bool drawsBlades() { return bladeCount > 0.5; }

// A blade vertex's color: its own, and an alpha that times its picture's (a blade's so high that
// its picture never cuts it out, a card's cut out by its cell).
vec4 bladeColor(Blade blade) { return vec4(blade.color, drawsCards() ? CARD_SOLID : BLADE_SOLID); }

// Where a vertex of the copy standing at `origin` is in its mesh: its blade's, or its own.
vec3 meshVertex(vec3 origin) { return drawsBlades() ? bladeAt(vertexPosition, origin).position : vertexPosition; }

// A copy's fade (x: kept as it fades out, keptOf's) and whether it is of blades (w): a blade
// mesh's all of it kept, as its blades thin out themselves, and w on. Near its sides a blade
// covers a pixel only in some frames, as the jitter moves it on and off: motion.hpp's
// onBladeEdge, from Blade's across.
vec4 bladesCopy(vec4 copy) { return drawsBlades() ? vec4(BLADE_KEPT, copy.yz, BLADE_COPY) : copy; }
)GLSL";

// The passes that write where things moved from (motion.hpp, lit_vertex.hpp's lit motion): where a
// blade vertex was the frame before. Its blades thin out by the camera's distance, so as the camera
// moves they shrink and grow; seen from where the camera was, the vertex is where it was then.
inline constexpr const char* kBladeMotion = R"GLSL(
uniform vec3 previousViewPos;  // the camera's position the frame before

// Where the blade vertex `encoded` of the copy at `origin` stood the frame before, in its mesh's
// space: `now`, unless its blades have thinned since (or it is no blade's).
vec3 bladeBefore(vec3 encoded, vec3 origin, vec3 now) {
  if (!drawsBlades()) return now;
  float before = bladeThinning(origin, previousViewPos);
  if (before == bladeThinning(origin, viewPos)) return now;
  return bladeThinned(encoded, origin, before).position;
}
)GLSL";

// The numbers the blade shader and the engine agree on, as GLSL constants.
inline std::string blade_limits() {
  return "const int MAX_BLADE_COLUMNS = " + std::to_string(render_math::kMostBladeColumns) +
         ";\nconst float BLADE_CEILING = " + std::to_string(kBladeCeiling) + ".0;\n";
}

}  // namespace redgem::shaders
