"""Rewrites a .glb in one canonical byte form, so the same scene exports to the same bytes.

Blender's glTF exporter does not promise an order: the vertices of a mesh (and their UVs
with them), the triangles, the accessors and the buffer views can all come out in a
different order from one run to the next, so regenerating a demo scene shows up as a
change even when nothing moved. The scene builders run every export through here.

What is put in a fixed order, by content alone:

- the vertices of every triangle primitive, sorted by all their attributes together
  (position, normal, UV, joints, morph targets, ...), identical vertices merged;
- the triangles, each turned so its smallest vertex comes first (the winding, and so
  the facing, is kept), then sorted;
- the accessors and buffer views, deduplicated by content and sorted by it, packed
  tightly with no strides;
- the JSON keys, sorted.

Nothing else is touched: nodes, meshes, materials, animations and images keep their
order and their values, and every attribute keeps its exact bytes. A file this does not
understand well enough to rewrite safely (sparse accessors, an extension that points at
accessors or buffer views in its own way, an external buffer) is returned unchanged
rather than risked. Pure Python, no bpy: tests/tools/glb_canonical_test.py covers it.
"""

import json
import struct

GLB_MAGIC = 0x46546C67
GLB_VERSION = 2
JSON_CHUNK = 0x4E4F534A
BIN_CHUNK = 0x004E4942
HEADER = struct.Struct("<III")
CHUNK_HEADER = struct.Struct("<II")
ALIGNMENT = 4

COMPONENT_SIZES = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}
COMPONENT_FORMATS = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
TYPE_COUNTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}
TRIANGLES = 4
ARRAY_BUFFER = 34962
ELEMENT_ARRAY_BUFFER = 34963

# Extensions whose data never points at an accessor or a buffer view, so renumbering
# those lists cannot break them. Anything else leaves the file as exported.
KNOWN_EXTENSION_PREFIXES = ("KHR_materials_", "KHR_texture_", "KHR_lights_", "REDGEM_")
KNOWN_EXTENSIONS = {"EXT_mesh_gpu_instancing", "EXT_texture_webp", "KHR_animation_pointer",
                    "KHR_mesh_quantization"}


class _UnsupportedError(Exception):
    """The file uses something the rewrite does not follow: leave it as it is."""


def _element_size(accessor):
    try:
        return COMPONENT_SIZES[accessor["componentType"]] * TYPE_COUNTS[accessor["type"]]
    except KeyError:
        raise _UnsupportedError(f"accessor of unknown shape: {accessor}") from None


def _payload(accessor, buffer_views, binary):
    """An accessor's elements packed tightly, or None when it has no buffer view (zeros)."""
    if "bufferView" not in accessor:
        return None
    view = buffer_views[accessor["bufferView"]]
    if view.get("buffer", 0) != 0:
        raise _UnsupportedError("accessor in an external buffer")
    size = _element_size(accessor)
    stride = view.get("byteStride", size)
    if stride < size:
        raise _UnsupportedError("buffer view stride smaller than an element")
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    count = accessor["count"]
    if count == 0:
        return b""
    end = start + stride * (count - 1) + size
    if start < 0 or end > len(binary):
        raise ValueError("accessor reaches past the binary chunk")
    if stride == size:
        return binary[start:start + size * count]
    return b"".join(binary[start + i * stride:start + i * stride + size] for i in range(count))


def _elements(accessor, payload):
    """One accessor's elements as a list of byte strings, zeros when it has no data."""
    size = _element_size(accessor)
    if payload is None:
        return [bytes(size)] * accessor["count"]
    return [payload[i * size:(i + 1) * size] for i in range(accessor["count"])]


def _bounds(accessor, elements):
    """The min/max an accessor over these elements must declare, component by component."""
    fmt = COMPONENT_FORMATS[accessor["componentType"]]
    columns = zip(*(struct.unpack(f"<{TYPE_COUNTS[accessor['type']]}{fmt}", e) for e in elements), strict=True)
    pairs = [(min(column), max(column)) for column in columns]
    return [low for low, _ in pairs], [high for _, high in pairs]


class _Accessors:
    """The accessors of the rewritten file, deduplicated by everything they hold."""

    def __init__(self, gltf, binary):
        self.original = gltf.get("accessors", [])
        self.buffer_views = gltf.get("bufferViews", [])
        self.binary = binary
        self.entries = []      # (template, payload, target) per distinct accessor
        self.by_key = {}
        self.referenced = set()

    def _intern(self, template, payload, target):
        key = (payload, target, json.dumps(template, sort_keys=True))
        if key not in self.by_key:
            self.by_key[key] = len(self.entries)
            self.entries.append((template, payload, target))
        return self.by_key[key]

    def original_entry(self, index):
        """The entry holding exactly what original accessor `index` holds."""
        accessor = self.original[index]
        if "sparse" in accessor or "extensions" in accessor:
            raise _UnsupportedError("sparse or extended accessor")
        template = {k: v for k, v in accessor.items() if k not in ("bufferView", "byteOffset")}
        target = None
        if "bufferView" in accessor:
            target = self.buffer_views[accessor["bufferView"]].get("target")
        return self._intern(template, _payload(accessor, self.buffer_views, self.binary), target)

    def rewritten(self, index, elements, target):
        """The entry for original accessor `index` holding `elements` instead, in that order."""
        accessor = self.original[index]
        template = {k: v for k, v in accessor.items()
                    if k not in ("bufferView", "byteOffset", "min", "max")}
        template["count"] = len(elements)
        if elements and ("min" in accessor or "max" in accessor):
            template["min"], template["max"] = _bounds(accessor, elements)
        return self._intern(template, b"".join(elements), target)

    def elements_of(self, index):
        accessor = self.original[index]
        if "sparse" in accessor or "extensions" in accessor:
            raise _UnsupportedError("sparse or extended accessor")
        return _elements(accessor, _payload(accessor, self.buffer_views, self.binary))

    def use(self, entry):
        self.referenced.add(entry)
        return entry


def _slots(primitive):
    """Every attribute of a primitive and its morph targets, in a fixed order."""
    attributes = primitive.get("attributes", {})
    targets = primitive.get("targets", [])
    # Together, in this order, the slots are a vertex.
    slots = [(name, attributes[name]) for name in sorted(attributes)]
    slots += [(f"target{number}:{name}", target[name])
              for number, target in enumerate(targets) for name in sorted(target)]
    return attributes, targets, slots


def _vertices(slots, accessors):
    """One tuple of attribute bytes per vertex, the slots in their fixed order."""
    columns = [accessors.elements_of(index) for _, index in slots]
    if any(len(column) != len(columns[0]) for column in columns):
        raise ValueError("primitive attributes disagree on the vertex count")
    return list(zip(*columns, strict=True))


def _corners(primitive, accessors, vertex_count):
    """The primitive's triangle corners as vertex numbers, and the index format if indexed."""
    if "indices" not in primitive:
        return list(range(vertex_count)), None
    index_accessor = accessors.original[primitive["indices"]]
    if "sparse" in index_accessor or "extensions" in index_accessor:
        raise _UnsupportedError("sparse or extended accessor")
    fmt = COMPONENT_FORMATS.get(index_accessor["componentType"])
    if fmt is None or index_accessor["type"] != "SCALAR":
        raise _UnsupportedError("indices that are not unsigned integers")
    payload = _payload(index_accessor, accessors.buffer_views, accessors.binary) or b""
    return list(struct.unpack(f"<{index_accessor['count']}{fmt}", payload)), fmt


def _triangles(vertices, corners):
    """The triangles in canonical order: each turned smallest vertex first, then sorted."""
    if len(corners) % 3 or any(corner >= len(vertices) for corner in corners):
        raise _UnsupportedError("primitive corners do not form triangles over its vertices")
    triangles = []
    for first in range(0, len(corners), 3):
        triangle = tuple(vertices[corner] for corner in corners[first:first + 3])
        # Turned, never flipped: the smallest vertex first, the winding as exported.
        triangles.append(min(triangle[i:] + triangle[:i] for i in range(3)))
    triangles.sort()
    return triangles


def _write_primitive(primitive, accessors, shape, triangles, fmt):
    """The primitive holding the canonical triangles, its accessors rewritten to match."""
    attributes, targets, slots = shape
    if fmt is not None:
        ordered = sorted({vertex for triangle in triangles for vertex in triangle})
        place = {vertex: number for number, vertex in enumerate(ordered)}
        index_elements = [struct.pack(f"<{fmt}", place[vertex])
                          for triangle in triangles for vertex in triangle]
        primitive["indices"] = accessors.use(
            accessors.rewritten(primitive["indices"], index_elements, ELEMENT_ARRAY_BUFFER))
    else:
        ordered = [vertex for triangle in triangles for vertex in triangle]

    rewritten = {}
    for column, (slot, index) in enumerate(slots):
        elements = [vertex[column] for vertex in ordered]
        rewritten[slot] = accessors.use(accessors.rewritten(index, elements, ARRAY_BUFFER))
    primitive["attributes"] = {name: rewritten[name] for name in attributes}
    if targets:
        primitive["targets"] = [
            {name: rewritten[f"target{number}:{name}"] for name in target}
            for number, target in enumerate(targets)]


def _canonical_primitive(primitive, accessors):
    """A triangle primitive with its vertices and triangles in canonical order."""
    shape = _slots(primitive)
    vertices = _vertices(shape[2], accessors)
    corners, fmt = _corners(primitive, accessors, len(vertices))
    _write_primitive(primitive, accessors, shape, _triangles(vertices, corners), fmt)


def _plain_primitive(primitive, accessors):
    """A primitive left in its exported order, its accessors still deduplicated."""
    primitive["attributes"] = {
        name: accessors.use(accessors.original_entry(index))
        for name, index in primitive.get("attributes", {}).items()}
    if "indices" in primitive:
        primitive["indices"] = accessors.use(accessors.original_entry(primitive["indices"]))
    if "targets" in primitive:
        primitive["targets"] = [
            {name: accessors.use(accessors.original_entry(index)) for name, index in target.items()}
            for target in primitive["targets"]]


def _check_extensions(gltf):
    for name in gltf.get("extensionsUsed", []) + gltf.get("extensionsRequired", []):
        if name not in KNOWN_EXTENSIONS and not name.startswith(KNOWN_EXTENSION_PREFIXES):
            raise _UnsupportedError(f"extension {name} may point at accessors or buffer views")


def _check_buffer_view_references(node, path=""):
    """Only accessors and images may point at a buffer view; anything else is not followed."""
    if isinstance(node, dict):
        for key, value in node.items():
            if key == "bufferView" and path not in ("accessors", "images"):
                raise _UnsupportedError(f"buffer view referenced from {path or 'the root'}")
            _check_buffer_view_references(value, path if path else key)
    elif isinstance(node, list):
        for value in node:
            _check_buffer_view_references(value, path)


def _check_rewritable(gltf):
    """Refuses, as not followed, a file whose references the rewrite cannot renumber."""
    _check_extensions(gltf)
    buffers = gltf.get("buffers", [])
    if len(buffers) > 1 or any("uri" in buffer for buffer in buffers):
        raise _UnsupportedError("external buffer")
    if any("extensions" in view for view in gltf.get("bufferViews", [])):
        raise _UnsupportedError("extended buffer view")
    _check_buffer_view_references(
        {key: value for key, value in gltf.items() if key != "bufferViews"})
    return buffers


def _rewrite_meshes(gltf, accessors):
    for mesh in gltf.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            if "extensions" in primitive:
                raise _UnsupportedError("extended primitive")
            if primitive.get("mode", TRIANGLES) == TRIANGLES and primitive.get("attributes"):
                _canonical_primitive(primitive, accessors)
            else:
                _plain_primitive(primitive, accessors)


def _rewrite_clips_and_skins(gltf, accessors):
    """Animation sampler and skin references, deduplicated like the primitives'."""
    for animation in gltf.get("animations", []):
        for sampler in animation.get("samplers", []):
            for key in ("input", "output"):
                sampler[key] = accessors.use(accessors.original_entry(sampler[key]))
    for skin in gltf.get("skins", []):
        if "inverseBindMatrices" in skin:
            skin["inverseBindMatrices"] = accessors.use(
                accessors.original_entry(skin["inverseBindMatrices"]))


def _rewrite_instancing(gltf, accessors):
    for node in gltf.get("nodes", []):
        instancing = node.get("extensions", {}).get("EXT_mesh_gpu_instancing")
        if instancing:
            instancing["attributes"] = {
                name: accessors.use(accessors.original_entry(index))
                for name, index in instancing.get("attributes", {}).items()}


def _image_views(gltf, binary):
    """The images' bytes, to join the same deduplicated pool as the accessors'."""
    views = []
    for image in gltf.get("images", []):
        if "bufferView" not in image:
            views.append(None)
            continue
        view = gltf["bufferViews"][image["bufferView"]]
        if view.get("buffer", 0) != 0:
            raise _UnsupportedError("image in an external buffer")
        start = view.get("byteOffset", 0)
        payload = binary[start:start + view["byteLength"]]
        if len(payload) != view["byteLength"]:
            raise ValueError("image reaches past the binary chunk")
        views.append((payload, None, view.get("name")))
    return views


def _entry_key(accessors, entry):
    """An accessor entry in content order, so numbering does not follow the exporter."""
    template, payload, target = accessors.entries[entry]
    return (payload is None, payload or b"", json.dumps(template, sort_keys=True), target or 0)


def _renumber_primitives(gltf, renumbered):
    # Primitive references hold entry numbers by now.
    for mesh in gltf.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            primitive["attributes"] = {name: renumbered[e]
                                       for name, e in primitive["attributes"].items()}
            if "indices" in primitive:
                primitive["indices"] = renumbered[primitive["indices"]]
            if "targets" in primitive:
                primitive["targets"] = [{name: renumbered[e] for name, e in target.items()}
                                        for target in primitive["targets"]]


def _renumber_references(gltf, renumbered):
    # Sampler, skin and instancing references hold entry numbers by now.
    for animation in gltf.get("animations", []):
        for sampler in animation.get("samplers", []):
            sampler["input"] = renumbered[sampler["input"]]
            sampler["output"] = renumbered[sampler["output"]]
    for skin in gltf.get("skins", []):
        if "inverseBindMatrices" in skin:
            skin["inverseBindMatrices"] = renumbered[skin["inverseBindMatrices"]]
    for node in gltf.get("nodes", []):
        instancing = node.get("extensions", {}).get("EXT_mesh_gpu_instancing")
        if instancing:
            instancing["attributes"] = {name: renumbered[e]
                                        for name, e in instancing["attributes"].items()}


def _view_pool(kept, accessors, image_views):
    """One buffer view per distinct payload, in content order."""
    views = {}
    for entry in kept:
        _, payload, target = accessors.entries[entry]
        if payload:
            views.setdefault((payload, target, None), None)
    for image_view in image_views:
        if image_view is not None:
            views.setdefault(image_view, None)
    return sorted(views, key=lambda view: (view[0], view[1] or 0, view[2] or ""))


def _pack_views(ordered_views):
    """The buffer views packed from the start of the binary chunk, tightly."""
    binary_out = bytearray()
    buffer_views = []
    for payload, target, name in ordered_views:
        binary_out += bytes(-len(binary_out) % ALIGNMENT)
        view = {"buffer": 0, "byteOffset": len(binary_out), "byteLength": len(payload)}
        if target is not None:
            view["target"] = target
        if name is not None:
            view["name"] = name
        buffer_views.append(view)
        binary_out += payload
    binary_out += bytes(-len(binary_out) % ALIGNMENT)
    return buffer_views, bytes(binary_out)


def _finish(gltf, kept, accessors, image_views, buffers):
    """The rewritten accessors and buffer views in place, the binary chunk packed."""
    ordered_views = _view_pool(kept, accessors, image_views)
    view_numbers = {view: number for number, view in enumerate(ordered_views)}
    buffer_views, binary_out = _pack_views(ordered_views)

    gltf["accessors"] = []
    for entry in kept:
        template, payload, target = accessors.entries[entry]
        accessor = dict(template)
        if payload:
            accessor["bufferView"] = view_numbers[(payload, target, None)]
        gltf["accessors"].append(accessor)
    gltf["bufferViews"] = buffer_views
    for image, image_view in zip(gltf.get("images", []), image_views, strict=True):
        if image_view is not None:
            image["bufferView"] = view_numbers[image_view]
    if buffers or binary_out:
        gltf["buffers"] = [{**{k: v for k, v in (buffers[0] if buffers else {}).items()
                               if k != "byteLength"},
                            "byteLength": len(binary_out)}]
    return gltf, binary_out


def _rewrite(gltf, binary):
    buffers = _check_rewritable(gltf)
    accessors = _Accessors(gltf, binary)
    _rewrite_meshes(gltf, accessors)
    _rewrite_clips_and_skins(gltf, accessors)
    _rewrite_instancing(gltf, accessors)
    image_views = _image_views(gltf, binary)

    kept = sorted(accessors.referenced, key=lambda entry: _entry_key(accessors, entry))
    renumbered = {entry: number for number, entry in enumerate(kept)}
    _renumber_primitives(gltf, renumbered)
    _renumber_references(gltf, renumbered)
    return _finish(gltf, kept, accessors, image_views, buffers)


def _chunks(data):
    """The .glb's chunks as (kind, bytes), refusing a truncated one."""
    offset = HEADER.size
    while offset < len(data):
        if offset + CHUNK_HEADER.size > len(data):
            raise ValueError("truncated chunk header")
        size, kind = CHUNK_HEADER.unpack_from(data, offset)
        chunk = data[offset + CHUNK_HEADER.size:offset + CHUNK_HEADER.size + size]
        if len(chunk) != size:
            raise ValueError("truncated chunk")
        yield kind, chunk
        offset += CHUNK_HEADER.size + size


def _check_header(data):
    if len(data) < HEADER.size:
        raise ValueError("not a .glb: shorter than its header")
    magic, version, length = HEADER.unpack_from(data)
    if magic != GLB_MAGIC or version != GLB_VERSION or length != len(data):
        raise ValueError("not a .glb this understands (magic, version or length)")


def _parse(data):
    """The JSON and the binary chunk, or None for a chunk whose meaning is not followed."""
    _check_header(data)
    gltf = None
    binary = b""
    for kind, chunk in _chunks(data):
        if kind == JSON_CHUNK and gltf is None:
            gltf = json.loads(chunk)
        elif kind == BIN_CHUNK and not binary:
            binary = chunk
        else:
            return None
    if not isinstance(gltf, dict):
        raise ValueError("not a .glb: no JSON chunk")
    return gltf, binary


def _serialize(gltf, binary):
    text = json.dumps(gltf, sort_keys=True, separators=(",", ":"),
                      ensure_ascii=False, allow_nan=False).encode("utf-8")
    text += b" " * (-len(text) % ALIGNMENT)
    chunks = CHUNK_HEADER.pack(len(text), JSON_CHUNK) + text
    if binary:
        chunks += CHUNK_HEADER.pack(len(binary), BIN_CHUNK) + binary
    return HEADER.pack(GLB_MAGIC, GLB_VERSION, HEADER.size + len(chunks)) + chunks


def canonicalize_glb(data):
    """The same .glb in canonical byte form, or `data` itself when it is not followed."""
    parsed = _parse(data)
    if parsed is None:
        return data   # a chunk whose meaning is not followed here
    gltf, binary = parsed
    try:
        gltf, binary = _rewrite(gltf, binary)
    except _UnsupportedError:
        return data
    return _serialize(gltf, binary)


def canonicalize_file(path):
    """Rewrites the .glb at `path` in canonical form, in place."""
    with open(path, "rb") as file:
        data = file.read()
    canonical = canonicalize_glb(data)
    if canonical != data:
        with open(path, "wb") as file:
            file.write(canonical)
    return canonical != data
