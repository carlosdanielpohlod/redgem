"""tools/blender/glb_canonical.py: the same scene, exported in a different order, writes
the same bytes. Vertex, triangle, accessor and buffer-view order, interleaving, padding
and JSON key order are the exporter's choices, not the scene's, so none of them may
survive into the file; the geometry, the winding and everything else must."""

import json
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "blender"))
import glb_canonical  # noqa: E402

POSITIONS = [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (1.0, 1.0, 0.0), (0.0, 1.0, 0.0)]
NORMALS = [(0.0, 0.0, 1.0)] * 4
UVS = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]
TRIANGLES = [(0, 1, 2), (0, 2, 3)]
OTHER_POSITIONS = [(x, y, 2.0) for x, y, _ in POSITIONS]   # a second mesh, sharing the indices
IMAGE = b"\x89PNG\r\n\x1a\n" + bytes(range(24))
TIMES = [0.0, 0.5, 1.0]
POSES = [(0.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 2.0, 0.0)]


def floats(rows):
    return b"".join(struct.pack(f"<{len(row)}f", *row) for row in rows)


def shorts(values):
    return struct.pack(f"<{len(values)}H", *values)


def make_glb(gltf, binary):
    text = json.dumps(gltf).encode()
    text += b" " * (-len(text) % 4)
    binary += bytes(-len(binary) % 4)
    chunks = struct.pack("<II", len(text), 0x4E4F534A) + text
    chunks += struct.pack("<II", len(binary), 0x004E4942) + binary
    return struct.pack("<III", 0x46546C67, 2, 12 + len(chunks)) + chunks


def scene(order, triangles, interleaved=False):
    """The quad, its twin and a picture and a clip, with vertices taken in `order`."""
    positions = [POSITIONS[i] for i in order]
    other = [OTHER_POSITIONS[i] for i in order]
    normals = [NORMALS[i] for i in order]
    uvs = [UVS[i] for i in order]
    place = {old: new for new, old in enumerate(order)}
    indices = [place[corner] for triangle in triangles for corner in triangle]

    payloads = []   # (bytes, target, stride or None)
    if interleaved:
        woven = b"".join(floats([position]) + floats([normal])
                         for position, normal in zip(positions, normals))
        payloads.append((woven, 34962, 24))
        views = [{"buffer": 0, "byteOffset": 0, "byteLength": len(woven),
                  "byteStride": 24, "target": 34962}]
        position_view, normal_offset = 0, 12
    else:
        payloads.append((floats(positions), 34962, None))
        payloads.append((floats(normals), 34962, None))
        views = []
        position_view, normal_offset = 0, 0
    payloads += [(floats(uvs), 34962, None), (shorts(indices), 34963, None),
                 (floats(other), 34962, None), (IMAGE, None, None),
                 (floats([(t,) for t in TIMES]), None, None), (floats(POSES), None, None)]

    binary = bytearray()
    offsets = []
    for payload, target, stride in payloads:
        binary += b"\xee" * (-len(binary) % 4)   # padding with something in it
        offsets.append(len(binary))
        binary += payload
        if stride is None:
            view = {"buffer": 0, "byteOffset": offsets[-1], "byteLength": len(payload)}
            if target is not None:
                view["target"] = target
            views.append(view)
    # Payload order is not view order when interleaved: the woven view came first.
    view_of = [0, 0, 1, 2, 3, 4, 5, 6] if interleaved else [0, 1, 2, 3, 4, 5, 6, 7]

    def accessor(payload, component, kind, count, extra=None, offset=0):
        made = {"bufferView": view_of[payload], "componentType": component,
                "type": kind, "count": count}
        if offset:
            made["byteOffset"] = offset
        made.update(extra or {})
        return made

    bounds = {"min": [min(c) for c in zip(*positions)], "max": [max(c) for c in zip(*positions)]}
    accessors = [
        accessor(0, 5126, "VEC3", 4, bounds),
        accessor(1, 5126, "VEC3", 4, offset=normal_offset),
        accessor(2, 5126, "VEC2", 4),
        accessor(3, 5123, "SCALAR", len(indices)),
        accessor(4, 5126, "VEC3", 4),
        accessor(6, 5126, "SCALAR", len(TIMES), {"min": [0.0], "max": [1.0]}),
        accessor(7, 5126, "VEC3", len(POSES)),
    ]
    gltf = {
        "asset": {"version": "2.0", "generator": "a test"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1]}],
        "nodes": [{"mesh": 0, "name": "Quad", "extras": {"collider": "box", "script": "quad.rb"}},
                  {"mesh": 1, "name": "Twin"}],
        "meshes": [
            {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                             "indices": 3, "material": 0}]},
            {"primitives": [{"attributes": {"POSITION": 4, "NORMAL": 1, "TEXCOORD_0": 2},
                             "indices": 3, "material": 0}]},
        ],
        "materials": [{"name": "Plain", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "textures": [{"source": 0}],
        "images": [{"bufferView": view_of[5], "mimeType": "image/png", "name": "skin"}],
        "animations": [{"samplers": [{"input": 5, "output": 6}],
                        "channels": [{"sampler": 0, "target": {"node": 0, "path": "translation"}}]}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(binary)}],
    }
    return make_glb(gltf, bytes(binary))


def read_glb(data):
    length = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20 + length])
    binary = data[28 + length:]
    return gltf, binary


class GlbCanonicalTest(unittest.TestCase):
    def test_vertex_triangle_and_layout_order_do_not_reach_the_bytes(self):
        plain = scene([0, 1, 2, 3], TRIANGLES)
        # Vertices permuted, triangles swapped and each turned, positions and normals woven
        # into one strided view: the same scene as another run of the exporter might write.
        shuffled = scene([2, 0, 3, 1], [(2, 3, 0), (1, 2, 0)], interleaved=True)
        self.assertNotEqual(plain, shuffled)
        self.assertEqual(glb_canonical.canonicalize_glb(plain),
                         glb_canonical.canonicalize_glb(shuffled))

    def test_canonical_bytes_are_a_fixed_point(self):
        once = glb_canonical.canonicalize_glb(scene([3, 1, 0, 2], [(3, 0, 2), (2, 1, 0)]))
        # (3, 0, 2) is the second triangle turned; (2, 1, 0) flips the first one's winding.
        self.assertEqual(once, glb_canonical.canonicalize_glb(once))

    def test_winding_is_kept(self):
        facing_up = glb_canonical.canonicalize_glb(scene([0, 1, 2, 3], TRIANGLES))
        flipped = glb_canonical.canonicalize_glb(scene([0, 1, 2, 3], [(0, 2, 1), (0, 3, 2)]))
        self.assertNotEqual(facing_up, flipped)

    def test_the_scene_around_the_geometry_is_kept(self):
        gltf, binary = read_glb(glb_canonical.canonicalize_glb(scene([1, 3, 0, 2],
                                                                     [(2, 3, 0), (0, 1, 2)])))
        self.assertEqual([node["name"] for node in gltf["nodes"]], ["Quad", "Twin"])
        self.assertEqual(gltf["nodes"][0]["extras"], {"collider": "box", "script": "quad.rb"})
        image = gltf["bufferViews"][gltf["images"][0]["bufferView"]]
        self.assertEqual(binary[image["byteOffset"]:image["byteOffset"] + image["byteLength"]],
                         IMAGE)
        sampler = gltf["animations"][0]["samplers"][0]
        times = gltf["accessors"][sampler["input"]]
        view = gltf["bufferViews"][times["bufferView"]]
        self.assertEqual(binary[view["byteOffset"]:view["byteOffset"] + view["byteLength"]],
                         floats([(t,) for t in TIMES]))
        self.assertEqual(times["min"], [0.0])
        position = gltf["accessors"][
            gltf["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
        self.assertEqual(position["min"], [0.0, 0.0, 0.0])
        self.assertEqual(position["max"], [1.0, 1.0, 0.0])
        self.assertEqual(gltf["buffers"][0]["byteLength"], len(binary))

    def test_a_non_indexed_primitive_is_ordered_by_its_triangles(self):
        def soup(triangles):
            corners = [corner for triangle in triangles for corner in triangle]
            payload = floats([POSITIONS[corner] for corner in corners])
            gltf = {"asset": {"version": "2.0"},
                    "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
                    "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3",
                                   "count": len(corners),
                                   "min": [0.0, 0.0, 0.0], "max": [1.0, 1.0, 0.0]}],
                    "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": len(payload),
                                     "target": 34962}],
                    "buffers": [{"byteLength": len(payload)}]}
            return make_glb(gltf, payload)

        self.assertEqual(glb_canonical.canonicalize_glb(soup(TRIANGLES)),
                         glb_canonical.canonicalize_glb(soup([(2, 3, 0), (1, 2, 0)])))

    def test_what_is_not_followed_is_left_as_exported(self):
        gltf, binary = read_glb(scene([0, 1, 2, 3], TRIANGLES))
        gltf["extensionsUsed"] = ["KHR_draco_mesh_compression"]
        draco = make_glb(gltf, binary)
        self.assertEqual(glb_canonical.canonicalize_glb(draco), draco)

        gltf, binary = read_glb(scene([0, 1, 2, 3], TRIANGLES))
        gltf["accessors"][0]["sparse"] = {"count": 0, "indices": {"bufferView": 0,
                                                                  "componentType": 5123},
                                          "values": {"bufferView": 0}}
        sparse = make_glb(gltf, binary)
        self.assertEqual(glb_canonical.canonicalize_glb(sparse), sparse)

    def test_a_file_that_is_not_a_glb_is_refused(self):
        with self.assertRaises(ValueError):
            glb_canonical.canonicalize_glb(b"not a scene at all")


if __name__ == "__main__":
    unittest.main()
