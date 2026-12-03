#!/usr/bin/env python3
"""Bounded additive writer for the verified IV CE type-0x24 core WPFL.

This is deliberately not a general WPFL serializer. Original segments stay at
their original offsets; only root dictionary pointers may change. New objects
are typed clones of records already demonstrated in this exact input. Unknown
fields and all existing dictionary entries/records remain intact. New immutable
dependencies may share original records, as existing particle graphs already do.

Layouts: pinned akifle47/ptfxwiz 7bbb5053 headers in ../../.. effects/upstream
and ../upstream; FourFury 0.13.3 only performs independent decoding. Runtime
behavior is not certified by successful serialization or static verification.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import zlib

sys.dont_write_bytecode = True
import fourfury
assert fourfury.__version__ == '0.13.3'
from fourfury.rsc import Rsc5Resource
from fourfury.wtd import read_rsc5_texture_dictionary
from fourfury.wdr import _WdrReader

MASK = 0x0fffffff
VBASE = 0x50000000
PBASE = 0x60000000
SLOTS = {'textures': 0, 'drawables': 8, 'particles': 12, 'emitters': 20, 'effects': 24}
NAMES = {'textures': 20, 'particles': 0x124, 'emitters': 0x1e0, 'effects': 0xf8}


def need(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def joaat(name):
    h = 0
    for c in name.lower().replace('\\', '/').encode('ascii'):
        h = (h + c) & 0xffffffff
        h = (h + (h << 10)) & 0xffffffff
        h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff
    h ^= h >> 11
    return (h + (h << 15)) & 0xffffffff


def pages(flags, physical=False):
    count = (flags >> (15 if physical else 0)) & 0x7ff
    exponent = (flags >> (26 if physical else 11)) & 15
    unit = 256 << exponent
    sizes = [16 * unit] * (count >> 4) + [unit * n for n in (8, 4, 2, 1) if count & n]
    result, cursor = [], 0
    for size in sizes:
        result.append((cursor, cursor + size))
        cursor += size
    return result


class View:
    def __init__(self, raw):
        self.raw = bytes(raw)
        self.rsc = Rsc5Resource.from_bytes(self.raw)
        need(self.rsc.version == 0x24, 'Only verified type-0x24 core WPFL is supported')
        self.v, self.p = self.rsc.virtual_data, self.rsc.physical_data
        self.dictionaries = {name: self.dictionary(slot) for name, slot in SLOTS.items()}
        self.by_name = {}
        for name, offset in NAMES.items():
            rows = {}
            for code, pointer in self.dictionaries[name]:
                text = self.text(self.u((pointer & MASK) + offset))
                need(joaat(text) == code, f'{name}: name/hash mismatch: {text}')
                need(text not in rows, f'{name}: duplicate name: {text}')
                rows[text] = pointer
            self.by_name[name] = rows

    def read(self, pointer, size, label='record'):
        base, offset = pointer >> 28, pointer & MASK
        need(base in (5, 6), f'{label}: invalid segment {pointer:#x}')
        data = self.v if base == 5 else self.p
        need(size >= 0 and offset <= len(data) - size, f'{label}: out-of-bounds {pointer:#x}+{size}')
        return data[offset:offset + size]

    def u(self, offset):
        need(0 <= offset <= len(self.v) - 4, f'virtual u32 out of range: {offset:#x}')
        return struct.unpack_from('<I', self.v, offset)[0]

    def text(self, pointer):
        need(pointer >> 28 == 5, f'String must be virtual: {pointer:#x}')
        start = pointer & MASK
        need(start < len(self.v), 'String starts out of bounds')
        end = self.v.find(b'\0', start, min(start + 512, len(self.v)))
        need(end >= start, f'Unterminated/oversized string {pointer:#x}')
        return self.v[start:end].decode('ascii')

    def array(self, offset, size=4):
        need(0 <= offset <= len(self.v) - 8, 'Array header out of range')
        pointer, count, capacity = struct.unpack_from('<IHH', self.v, offset)
        need(count <= capacity, f'Array count exceeds capacity at {offset:#x}')
        need(capacity <= 8192, f'Unexpected large array at {offset:#x}')
        if not count:
            return []
        need(pointer >> 28 == 5, 'Array data must be virtual')
        self.read(pointer, count * size, 'array data')
        return [(pointer & MASK) + i * size for i in range(count)]

    def dictionary(self, slot):
        pointer = self.u(slot)
        need(pointer >> 28 == 5, 'Dictionary must be virtual')
        self.read(pointer, 32, 'dictionary')
        offset = pointer & MASK
        codes, items = self.array(offset + 16), self.array(offset + 24)
        need(len(codes) == len(items), 'Dictionary hash/pointer count mismatch')
        rows = [(self.u(a), self.u(b)) for a, b in zip(codes, items)]
        need([x[0] for x in rows] == sorted({x[0] for x in rows}), 'Dictionary hashes must be sorted and unique')
        for _, item in rows:
            self.read(item, 4, 'dictionary item')
        return rows

    def lookup(self, dictionary, name):
        if dictionary in self.by_name:
            need(name in self.by_name[dictionary], f'Missing {dictionary}: {name}')
            return self.by_name[dictionary][name]
        code = joaat(name)
        rows = [p for h, p in self.dictionaries[dictionary] if h == code]
        need(len(rows) == 1, f'Missing/nonunique {dictionary}: {name}')
        return rows[0]

    def events(self, effect):
        pointer = self.lookup('effects', effect) if isinstance(effect, str) else effect
        self.read(pointer, 0x1a0, 'effect')
        result = []
        for offset in self.array((pointer & MASK) + 0x130):
            event = self.u(offset)
            raw = self.read(event, 0x50, 'emitter event')
            need(struct.unpack_from('<I', raw, 0x14)[0] == 0, 'Selected event must be EMITTER')
            emitter_name, particle_name, emitter, particle = struct.unpack_from('<4I', raw, 0x40)
            en, pn = self.text(emitter_name), self.text(particle_name)
            need(self.lookup('emitters', en) == emitter, 'Event emitter name/reference mismatch')
            need(self.lookup('particles', pn) == particle, 'Event particle name/reference mismatch')
            need(self.read(particle + 0x128, 10).split(b'\0')[0] == b'ptxmodel', 'Selected particle must be ptxmodel')
            result.append({'pointer': event, 'emitter': emitter, 'emitter_name': en,
                           'particle': particle, 'particle_name': pn})
        return result

    def drawable_pairs(self, particle):
        pointer = self.lookup('particles', particle) if isinstance(particle, str) else particle
        result = []
        for offset in self.array((pointer & MASK) + 0x168, 8):
            np, drawable = struct.unpack_from('<II', self.v, offset)
            name = self.text(np)
            need(self.lookup('drawables', name) == drawable, 'Particle drawable name/reference mismatch')
            result.append((name, drawable))
        return result

    def keyframe(self, offset):
        return [{'time': struct.unpack_from('<f', self.v, x)[0],
                 'value': list(struct.unpack_from('<4f', self.v, x + 16)),
                 'delta': list(struct.unpack_from('<4f', self.v, x + 32))}
                for x in self.array(offset + 24, 48)]

    def emitter_summary(self, name):
        pointer = self.lookup('emitters', name)
        o = pointer & MASK
        result = {'name': name, 'pointer': hex(pointer), 'duration': struct.unpack_from('<f', self.v, o + 8)[0]}
        for i, prop in enumerate(('rate', 'distance', 'time_scale', 'life', 'speed', 'size', 'acceleration', 'dampening', 'matrix_weight', 'inherit_velocity')):
            result[prop] = self.keyframe(o + 0x24 + i * 40)
        domain = self.u(o + 0x14)
        d = domain & MASK
        self.read(domain, 0x130, 'emitter domain')
        result['domain'] = {'type': self.u(d + 8), 'world_space': self.v[d + 0x124], 'point_relative': self.v[d + 0x125]}
        for i, prop in enumerate(('position', 'direction', 'size', 'inner')):
            result['domain'][prop] = self.keyframe(d + 0x10 + i * 40)
        return result

    def actual_vertices(self, buffer_pointer):
        """Read live serialized vertices explicitly through grcVertexBuffer+0x18."""
        raw = self.read(buffer_pointer, 0x40, 'vertex buffer')
        count = struct.unpack_from('<H', raw, 4)[0]
        stride = struct.unpack_from('<I', raw, 12)[0]
        pointer = struct.unpack_from('<I', raw, 24)[0]
        need(pointer >> 28 == 6, 'Actual litter vertex data must be physical')
        return self.read(pointer, count * stride, 'actual +0x18 vertex data')

    def evolution_summary(self, group_pointer):
        if not group_pointer:
            return None
        group = group_pointer & MASK
        result = {'pointer': hex(group_pointer), 'evolutions': []}
        for slot in self.array(group):
            ep = self.u(slot)
            e = ep & MASK
            item = {'name': self.text(self.u(e)), 'lists': []}
            for li, ps in enumerate(self.array(e + 4)):
                pl = self.u(ps) & MASK
                props = []
                for pp in self.array(pl + 0x28):
                    pointer = self.u(pp)
                    po = pointer & MASK
                    props.append({'pointer': hex(pointer), 'regid': self.u(po + 0x28), 'keyframes': self.keyframe(po)})
                item['lists'].append({'category': li, 'indices': self.v[pl:pl + 40].hex(), 'properties': props})
            result['evolutions'].append(item)
        return result


def load_dds(raw):
    """Validate conventional 2D DDS, returning exact pixel bytes without encoding."""
    need(raw[:4] == b'DDS ' and len(raw) >= 128, 'Expected DDS header')
    need(struct.unpack_from('<I', raw, 4)[0] == 124, 'Unexpected DDS header size')
    flags, height, width, pitch, depth, count = struct.unpack_from('<6I', raw, 8)
    pf_size, pf_flags, fourcc, bits, rmask, gmask, bmask, amask = struct.unpack_from('<8I', raw, 76)
    caps, caps2, caps3, caps4, reserved = struct.unpack_from('<5I', raw, 108)
    need(pf_size == 32 and not caps2 and depth in (0, 1), 'Only single 2D DDS is supported')
    need(0 < width <= 4096 and 0 < height <= 4096, 'DDS dimensions outside bounded range')
    need(width & (width - 1) == 0 and height & (height - 1) == 0, 'DDS dimensions must be powers of two')
    count = count if flags & 0x20000 else 1
    need(0 < count <= 1 + int(math.log2(max(width, height))), 'Invalid DDS mip count')
    sizes = []
    if pf_flags & 4:
        need(fourcc in (0x31545844, 0x33545844, 0x35545844, 21), 'Unsupported DDS FourCC/D3DFORMAT')
        fmt = fourcc
    else:
        need(pf_flags & 0x40 and bits == 32 and (rmask, gmask, bmask, amask) == (0xff0000, 0xff00, 0xff, 0xff000000),
             'Uncompressed DDS must use A8R8G8B8 byte layout (BGRA)')
        fmt = 21
    for i in range(count):
        w, h = max(1, width >> i), max(1, height >> i)
        sizes.append(w * h * 4 if fmt == 21 else max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * (8 if fmt == 0x31545844 else 16))
    data = raw[128:]
    need(len(data) == sum(sizes), 'DDS pixel bytes do not match mip chain')
    stride = width * 4 if fmt == 21 else width // 2 if fmt == 0x31545844 else width
    return {'width': width, 'height': height, 'format': fmt, 'stride': stride, 'mips': count,
            'sizes': sizes, 'data': data, 'dds_sha256': sha(raw)}


class Arena:
    """Append without moving any original byte or crossing a native large page."""
    def __init__(self, original, page_size, base):
        self.data = bytearray(original)
        self.original_size = len(original)
        self.page_size = page_size
        self.base = base
        self.spans = []

    def add(self, data, label, alignment=16):
        need(0 < len(data) <= self.page_size, f'{label}: cannot fit one native resource page')
        offset = (len(self.data) + alignment - 1) // alignment * alignment
        if offset // self.page_size != (offset + len(data) - 1) // self.page_size:
            offset = (offset // self.page_size + 1) * self.page_size
        need(offset + len(data) < 0x10000000, 'Pointer offset exceeds RSC5 address range')
        self.data.extend(bytes(offset - len(self.data)))
        self.data.extend(data)
        pointer = self.base | offset
        self.spans.append({'pointer': hex(pointer), 'bytes': len(data), 'label': label})
        return pointer


class Writer:
    def __init__(self, raw):
        self.source = View(raw)
        flags = self.source.rsc.flags
        self.va = Arena(self.source.v, (256 << ((flags >> 11) & 15)) * 16, VBASE)
        self.pa = Arena(self.source.p, (256 << ((flags >> 26) & 15)) * 16, PBASE)
        self.additions = {name: {} for name in SLOTS}
        self.replacements = {name: {} for name in SLOTS}
        self.operations = []
        self.allow_prefix = set()
        self.texture_refcounts = {}
        self.emitter_refcounts = {}
        self.particle_refcounts = {}

    @property
    def v(self):
        return self.va.data

    def put(self, pointer, delta, fmt, *values):
        need(pointer >> 28 == 5, 'Can patch virtual clones only')
        offset = (pointer & MASK) + delta
        need(offset >= self.va.original_size, 'Attempt to mutate an original record')
        struct.pack_into(fmt, self.v, offset, *values)

    def clone(self, pointer, size, label):
        need(pointer >> 28 == 5, 'Virtual clone expected')
        return self.va.add(self.source.read(pointer, size, label), label)

    def string(self, text):
        need(text and len(text) < 128 and all(c in 'abcdefghijklmnopqrstuvwxyz0123456789_' for c in text), 'New resource names must be bounded lowercase identifiers')
        return self.va.add(text.encode('ascii') + b'\0', 'name/' + text)

    def add_named(self, dictionary, name, pointer):
        code = joaat(name)
        need(code not in {h for h, _ in self.source.dictionaries[dictionary]}, f'Existing {dictionary} name/hash: {name}')
        need(code not in self.additions[dictionary], f'Duplicate addition: {name}')
        self.additions[dictionary][code] = pointer

    def texture(self, name, template_name, dds_raw):
        template = self.source.lookup('textures', template_name)
        info = load_dds(dds_raw)
        pointer = self.clone(template, 80, 'texture/' + name)
        np = self.string(name)
        pixels = self.pa.add(info['data'], 'texture-mips/' + name, 256)
        self.put(pointer, 20, '<I', np)
        self.put(pointer, 28, '<HHIHBB', info['width'], info['height'], info['format'], info['stride'], 0, info['mips'])
        # grcTexturePC copy construction explicitly resets runtime linked-list
        # previous/next links and reference count. Texture data/name are owned.
        self.put(pointer, 10, '<H', 1)
        self.put(pointer, 64, '<III', 0, 0, pixels)
        self.texture_refcounts[pointer] = 1  # dictionary ownership
        self.add_named('textures', name, pointer)
        self.operations.append({'op': 'texture', 'name': name, 'template': template_name,
                                **{k: v for k, v in info.items() if k != 'data'}, 'pixel_sha256': sha(info['data'])})
        return pointer

    def drawable(self, name, template_name, texture_pointer, normalize_uv=True):
        """Clone typed drawable/material/geometry path, sharing unchanged indices."""
        template = self.source.lookup('drawables', template_name)
        original = _WdrReader(self.source.rsc).parse_drawable(template, has_lights=False)
        need(original.skeleton is None and original.shader_group is not None, 'Expected unskinned particle drawable')
        need(self.source.u((template & MASK) + 4) == 0, 'Unexpected owned drawable page map')
        pointer = self.clone(template, 0x80, 'drawable/' + name)
        original_offset = template & MASK
        sg = self.source.u(original_offset + 8)
        group = self.clone(sg, 0x50, 'shader-group/' + name)
        # Selected litter shader groups have no owned texture dictionary.
        need(self.source.u((sg & MASK) + 4) == 0, 'Unexpected drawable texture dictionary')
        shader_pointers = []
        for shader in original.shader_group.shaders:
            need(shader.file_name == 'gta_rmptfx_mesh.sps', 'Unexpected litter material shader')
            sp = self.clone(shader._pointer, 0x60, 'shader/' + name)
            so = shader._pointer & MASK
            count = self.source.u(so + 28)
            param_pointer = self.source.u(so + 20)
            total_size = self.source.u(so + 32)
            need(0 < total_size <= 4096 and count * 4 <= total_size, 'Unexpected shader instance bank')
            bank = bytearray(self.source.read(param_pointer, total_size, 'contiguous shader instance bank'))
            new_bank = self.va.add(bank, 'shader-instance-bank/' + name)
            types_pointer = self.source.u(so + 36)
            types = self.source.read(types_pointer, count, 'shader types')
            hashes_pointer = self.source.u(so + 52)
            need(param_pointer <= types_pointer and types_pointer + count <= param_pointer + total_size,
                 'Shader type table must be inside its contiguous instance bank')
            need(param_pointer <= hashes_pointer and hashes_pointer + count * 4 <= param_pointer + total_size,
                 'Shader hash table must be inside its contiguous instance bank')
            replaced = 0
            for i, typ in enumerate(types):
                if typ == 0:
                    struct.pack_into('<I', bank, i * 4, texture_pointer)
                    if texture_pointer in self.texture_refcounts:
                        self.texture_refcounts[texture_pointer] += 1
                        self.put(texture_pointer, 10, '<H', self.texture_refcounts[texture_pointer])
                    replaced += 1
                else:
                    old_value = struct.unpack_from('<I', bank, i * 4)[0]
                    need(param_pointer <= old_value and old_value + 16 * typ <= param_pointer + total_size,
                         'Shader vectors must be inside their contiguous instance bank')
                    struct.pack_into('<I', bank, i * 4, new_bank + old_value - param_pointer)
            need(replaced == 1, 'Expected exactly one litter diffuse texture')
            self.v[new_bank & MASK:(new_bank & MASK) + total_size] = bank
            self.put(sp, 20, '<I', new_bank)
            self.put(sp, 36, '<I', new_bank + types_pointer - param_pointer)
            self.put(sp, 52, '<I', new_bank + hashes_pointer - param_pointer)
            shader_pointers.append(sp)
        arr = self.va.add(struct.pack('<' + 'I' * len(shader_pointers), *shader_pointers), 'shader-array/' + name)
        self.put(group, 8, '<IHH', arr, len(shader_pointers), len(shader_pointers))
        # These auxiliary arrays contain raw format/mapping data, not pointers.
        for field, item_size in [(16, 4), (24, 4), (32, 4), (40, 4), (48, 4), (56, 8), (64, 4), (72, 4)]:
            locations = self.source.array((sg & MASK) + field, item_size)
            if locations:
                need(field >= 56, 'Unexpected unknown nonempty shader-group owned array')
                array = self.va.add(self.source.v[locations[0]:locations[0] + len(locations) * item_size], 'shader-group-aux/' + name)
                self.put(group, field, '<IHH', array, len(locations), len(locations))
        self.put(pointer, 8, '<I', group)
        uv_changes = []
        for level, lod in enumerate(original.lods):
            if lod is None:
                continue
            old_lod = self.source.u(original_offset + 64 + level * 4)
            new_lod = self.clone(old_lod, 0x10, 'lod/' + name)
            models = []
            for model in lod.models:
                old_model = model._pointer
                new_model = self.clone(old_model, 0x20, 'model/' + name)
                geometries = []
                for geometry in model.geometries:
                    new_geometry = self.clone(geometry._pointer, 0x50, 'geometry/' + name)
                    need(not geometry.bone_ids and self.source.u((geometry._pointer & MASK) + 56) == 0,
                         'Unexpected owned bone palette')
                    need(self.source.u((geometry._pointer & MASK) + 0x44) == 0, 'Unexpected owned instance vertex buffer')
                    for i, vb in enumerate(geometry.vertex_buffers):
                        if vb is None:
                            continue
                        need(vb.locked == 0 and vb.stride == 36, 'Unexpected litter vertex layout/locked state')
                        need([(int(e.semantic), int(e.element_type), e.offset) for e in vb.layout.elements] == [(0, 6, 0), (3, 6, 12), (4, 9, 24), (6, 5, 28)], 'Unexpected litter vertex declaration')
                        new_vb = self.clone(vb._pointer, 0x40, 'vertex-buffer/' + name)
                        layout = self.source.u((vb._pointer & MASK) + 16)
                        self.put(new_vb, 16, '<I', self.clone(layout, 16, 'vertex-layout/' + name))
                        # +0x08 mLockedData is stale runtime storage in these
                        # shipped records. Only +0x18 mVertexData is serialized
                        # as a live dependency by the pinned upstream class.
                        actual_data = self.source.actual_vertices(vb._pointer)
                        data = bytearray(actual_data)
                        need(len(data) == vb.vertex_count * vb.stride, 'Missing actual vertex data')
                        uv = [struct.unpack_from('<2f', data, j * vb.stride + 28) for j in range(vb.vertex_count)]
                        need(all(math.isfinite(x) for pair in uv for x in pair), 'Nonfinite real UV')
                        bounds = [(min(x[a] for x in uv), max(x[a] for x in uv)) for a in (0, 1)]
                        need(all(hi > lo for lo, hi in bounds), 'Degenerate atlas UV range')
                        if normalize_uv:
                            for j, pair in enumerate(uv):
                                mapped = [(pair[a] - bounds[a][0]) / (bounds[a][1] - bounds[a][0]) for a in (0, 1)]
                                struct.pack_into('<2f', data, j * vb.stride + 28, *mapped)
                        new_data = self.pa.add(data, 'vertices/' + name, 16)
                        self.put(new_vb, 24, '<I', new_data)
                        self.put(new_geometry, 12 + i * 4, '<I', new_vb)
                        uv_changes.append({'original_vertex_buffer': hex(vb._pointer), 'new_vertex_buffer': hex(new_vb),
                                           'vertices': vb.vertex_count, 'stride': vb.stride, 'normalized': normalize_uv,
                                           'source_uv_bounds': bounds, 'original_vertex_sha256': sha(actual_data),
                                           'new_vertex_sha256': sha(data)})
                    for i, ib in enumerate(geometry.index_buffers):
                        if ib is None:
                            continue
                        new_ib = self.clone(ib._pointer, 0x30, 'index-buffer/' + name)
                        data_pointer = self.source.u((ib._pointer & MASK) + 8)
                        data = self.source.read(data_pointer, len(ib.indices) * 2, 'index data')
                        self.put(new_ib, 8, '<I', self.pa.add(data, 'indices/' + name))
                        self.put(new_geometry, 28 + i * 4, '<I', new_ib)
                    geometries.append(new_geometry)
                geo_array = self.va.add(struct.pack('<' + 'I' * len(geometries), *geometries), 'geometry-array/' + name)
                self.put(new_model, 4, '<IHH', geo_array, len(geometries), len(geometries))
                for field, size in [(12, (len(geometries) + (1 if len(geometries) > 1 else 0)) * 16), (16, len(geometries) * 2)]:
                    data_pointer = self.source.u((old_model & MASK) + field)
                    if data_pointer:
                        self.put(new_model, field, '<I', self.va.add(self.source.read(data_pointer, size), 'model-data/' + name))
                models.append(new_model)
            model_array = self.va.add(struct.pack('<' + 'I' * len(models), *models), 'model-array/' + name)
            self.put(new_lod, 0, '<IHH', model_array, len(models), len(models))
            self.put(pointer, 64 + level * 4, '<I', new_lod)
        self.add_named('drawables', name, pointer)
        self.operations.append({'op': 'drawable', 'name': name, 'template': template_name,
                                'pointer': hex(pointer), 'texture_pointer': hex(texture_pointer), 'vertices': uv_changes})
        return pointer

    def particle(self, name, template_name, drawables):
        template = self.source.lookup('particles', template_name)
        need(self.source.read(template + 0x128, 10).split(b'\0')[0] == b'ptxmodel', 'Particle template must be ptxmodel')
        pointer = self.clone(template, 0x6a0, 'particle/' + name)
        self.put(pointer, 4, '<I', 0)
        self.particle_refcounts[pointer] = 0
        need(not self.source.array((template & MASK) + 0x178), 'Unexpected owned bias links in selected particle')
        need(self.source.u((template & MASK) + 0x178) == 0 and self.source.u((template & MASK) + 0x170) == 0,
             'Unexpected nonempty owned particle auxiliary data')
        need(self.source.u((template & MASK) + 0x80) == 0 and self.source.u((template & MASK) + 0xf0) == 0,
             'Selected litter particle unexpectedly triggers child effects')
        self.put(pointer, 0x124, '<I', self.string(name))
        need(0 < len(drawables) <= 64, 'Bounded nonempty drawable selection expected')
        pairs = []
        for dn, dp in drawables:
            known = dict(self.source.dictionaries['drawables']) | self.additions['drawables']
            need(known.get(joaat(dn)) == dp, 'Drawable name/reference must match dictionary')
            pairs.extend((self.string(dn), dp))
        array = self.va.add(struct.pack('<' + 'I' * len(pairs), *pairs), 'drawable-pairs/' + name)
        self.put(pointer, 0x168, '<IHH', array, len(drawables), len(drawables))
        # rmPtxfxProp::field_2C points to its own small state byte when local.
        # Relocate these 25 typed interior owners in a cloned model rule
        # (15 base properties plus 10 ptxModel properties, size 0x524).
        for i in range(25):
            delta = 0x174 + 0x10 + i * 0x34 + 0x2c
            owner = self.source.u((template & MASK) + delta)
            if template <= owner < template + 0x6a0:
                self.put(pointer, delta, '<I', pointer + (owner - template))
        self.add_named('particles', name, pointer)
        self.operations.append({'op': 'particle', 'name': name, 'template': template_name,
                                'drawables': [x[0] for x in drawables], 'pointer': hex(pointer)})
        return pointer

    def _set_flat_keyframe(self, record, delta, value, label):
        offset = (record & MASK) + delta
        entry_offsets = self.source.array(offset + 24, 48) if offset < len(self.source.v) else None
        if entry_offsets is None:
            entries_pointer, count, capacity = struct.unpack_from('<IHH', self.v, offset + 24)
            need(count == capacity == 1, f'{label}: only demonstrated one-entry curves are editable')
            entry = bytearray(self.source.read(entries_pointer, 48, label))
        else:
            need(len(entry_offsets) == 1, f'{label}: only one-entry curves are editable')
            entry = bytearray(self.source.v[entry_offsets[0]:entry_offsets[0] + 48])
        need(struct.unpack_from('<f', entry)[0] == 0.0, f'{label}: unexpected curve time')
        need(all(math.isfinite(x) for x in value), f'{label}: nonfinite values')
        struct.pack_into('<4f', entry, 16, *value)
        struct.pack_into('<4f', entry, 32, 0.0, 0.0, 0.0, 0.0)
        self.put(record, delta + 24, '<IHH', self.va.add(entry, label), 1, 1)

    def emitter(self, name, template_name, *, rate=None, life=None, domain_template=None, domain_size=None, duration=None):
        template = self.source.lookup('emitters', template_name)
        pointer = self.clone(template, 0x1f0, 'emitter/' + name)
        self.put(pointer, 4, '<I', 0)
        self.emitter_refcounts[pointer] = 0
        self.put(pointer, 0x1e0, '<I', self.string(name))
        if duration is not None:
            need(0.1 <= duration <= 30.0, 'Emitter duration outside bounded range')
            self.put(pointer, 8, '<f', duration)
        for i in range(10):
            delta = 0x1b8 + i * 4
            ref = self.source.u((template & MASK) + delta)
            if template <= ref < template + 0x1f0:
                self.put(pointer, delta, '<I', pointer + (ref - template))
        if rate is not None:
            need(0.0 < rate <= 8.0, 'Rate outside bounded range')
            self._set_flat_keyframe(pointer, 0x24, (rate, rate, 0.0, 0.0), 'rate/' + name)
        if life is not None:
            need(0.1 <= life[0] <= life[1] <= 10.0, 'Lifetime outside bounded range')
            self._set_flat_keyframe(pointer, 0x24 + 3 * 40, (*life, 0.0, 0.0), 'life/' + name)
        for field in (0x14, 0x1c):
            source_emitter = self.source.lookup('emitters', (domain_template or template_name) if field == 0x14 else template_name)
            domain = self.source.u((source_emitter & MASK) + field)
            typ = self.source.u((domain & MASK) + 8)
            need(typ in (0, 1, 2, 3), 'Unknown emitter domain class')
            size = 0x160 if typ in (0, 2) else 0x140
            new_domain = self.clone(domain, size, ('emitter-domain/' if field == 0x14 else 'velocity-domain/') + name)
            need(self.source.u((domain & MASK) + 0x11c) == 0, 'Unexpected nested owned domain data')
            if domain_size is not None and field == 0x14:
                need(typ == 2, 'Only demonstrated cylinder size overrides supported')
                need(all(0 < x <= 2.0 for x in domain_size), 'Cylinder size outside bounded range')
                self._set_flat_keyframe(new_domain, 0x60, (*domain_size, 0.0), 'domain-size/' + name)
            self.put(pointer, field, '<I', new_domain)
        self.add_named('emitters', name, pointer)
        self.operations.append({'op': 'emitter', 'name': name, 'template': template_name,
                                'rate': rate, 'life': life, 'domain_template': domain_template, 'domain_size': domain_size, 'duration': duration,
                                'pointer': hex(pointer)})
        return pointer

    def motion_evolution(self, template_group, label, motion_only=True):
        """Keep only existing wind particle overrides in an event's four lists.

        Source evolution nodes contain register IDs/index maps and keyframe data,
        not references to a particle object. The owning event supplies mRule.
        Filtering keeps each source category/name index, and its original blend
        map, but makes all unwanted per-register lookup indices 0xff, exactly
        matching the numerous demonstrated empty source lists.
        """
        need(template_group != 0, 'Motion evolution needs a source group')
        g = template_group & MASK
        self.source.read(template_group, 0x30, 'evolution group')
        need(self.source.u(g + 0x24) == 0, 'Only source groups with computed index map null are supported')
        new_group = self.clone(template_group, 0x30, 'evolution-group/' + label)
        evolutions = []
        retained = []
        for evo_slot in self.source.array(g):
            ep = self.source.u(evo_slot)
            e = ep & MASK
            name = self.source.text(self.source.u(e))
            new_evo = self.clone(ep, 0x14, 'evolution/' + label + '/' + name)
            lists = self.source.array(e + 4)
            need(len(lists) == (4 if motion_only else 1), 'Unexpected selected evolution property categories')
            new_lists = []
            for category, prop_slot in enumerate(lists):
                plp = self.source.u(prop_slot)
                keep = not motion_only or (name == 'wind' and category == 3)
                if keep:
                    # Deep-copy every owned object/pointer array. Primitive
                    # keyframe entry arrays have no interior pointers and are
                    # immutable source parameter data, so may remain shared.
                    new_pl = self.clone(plp, 0x30, 'evolution-properties/' + label)
                    props = []
                    for prop_slot in self.source.array((plp & MASK) + 0x28):
                        props.append(self.clone(self.source.u(prop_slot), 0x2c, 'evolution-property/' + label))
                    if props:
                        prop_array = self.va.add(struct.pack('<' + 'I' * len(props), *props), 'evolution-property-array/' + label)
                    else:
                        prop_array = 0
                    self.put(new_pl, 40, '<IHH', prop_array, len(props), len(props))
                    new_lists.append(new_pl)
                    retained.append({'evolution': name, 'category': category, 'pointer': hex(plp)})
                else:
                    pl = bytearray(self.source.read(plp, 0x30, 'evolution property list'))
                    pl[:40] = b'\xff' * 40
                    struct.pack_into('<IHH', pl, 40, 0, 0, 0)
                    new_lists.append(self.va.add(pl, 'empty-evolution-properties/' + label))
            array = self.va.add(struct.pack('<' + 'I' * len(new_lists), *new_lists), 'evolution-property-lists/' + label)
            self.put(new_evo, 4, '<IHH', array, len(new_lists), len(new_lists))
            evolutions.append(new_evo)
        need(retained, 'No source wind particle motion properties found')
        array = self.va.add(struct.pack('<' + 'I' * len(evolutions), *evolutions), 'evolution-list/' + label)
        self.put(new_group, 0, '<IHH', array, len(evolutions), len(evolutions))
        blends = self.source.array(g + 8, 8)
        blend_data = bytearray()
        for blend in blends:
            raw = bytearray(self.source.v[blend:blend + 8])
            data_pointer, count, capacity = struct.unpack_from('<IHH', raw)
            need(count == capacity == 40, 'Unexpected evolution blend-mode payload size')
            new_data = self.va.add(self.source.read(data_pointer, 40), 'evolution-blend-data/' + label)
            struct.pack_into('<I', raw, 0, new_data)
            blend_data.extend(raw)
        if blend_data:
            new_blends = self.va.add(blend_data, 'evolution-blend-array/' + label)
        else:
            new_blends = 0
        self.put(new_group, 8, '<IHH', new_blends, len(blends), len(blends))
        self.operations.append({'op': 'motion_evolution', 'name': label, 'source': hex(template_group),
                                'pointer': hex(new_group), 'motion_only': motion_only, 'retained_source_property_lists': retained})
        return new_group

    def effect(self, name, template_name, events, *, remove_evolution=True, motion_only=False, duration=None, replace_existing=False):
        """events: [{template_effect, template_particle, particle, emitter}].

        particle/emitter are (dictionary_name, pointer) pairs. Empty events is
        permitted only for an explicit named existing-effect replacement.
        """
        template = self.source.lookup('effects', template_name)
        pointer = self.clone(template, 0x1a0, 'effect/' + name)
        need(self.source.u((template & MASK) + 0x108) == 0, 'Unexpected effect auxiliary runtime pointer')
        self.put(pointer, 0xf8, '<I', self.string(name))
        self.put(pointer, 0x138, '<I', pointer)  # ptxTimeline::mEffectRule
        if duration is not None:
            need(0.1 <= duration <= 30.0, 'Effect duration outside bounded range')
            self.put(pointer, 0x15c, '<2f', duration, duration)
            need(struct.unpack_from('<i', self.source.v, (template & MASK) + 0x12c)[0] == -1, 'Selected source effect must loop indefinitely')
        need(not (remove_evolution and motion_only), 'Choose clear or filtered motion evolution')
        if remove_evolution:
            self.put(pointer, 0x100, '<I', 0)
        else:
            root_group = self.source.u((template & MASK) + 0x100)
            if root_group:
                self.put(pointer, 0x100, '<I', self.motion_evolution(root_group, name + '/root', motion_only=False))
        event_ptrs = []
        need(events or replace_existing, 'New custom effect needs events')
        for item in events:
            source = [e for e in self.source.events(item['template_effect']) if e['particle_name'] == item['template_particle']]
            need(len(source) == 1, 'Event template must be unique')
            event = self.clone(source[0]['pointer'], 0x50, 'event/' + name)
            if remove_evolution:
                self.put(event, 0xc, '<I', 0)
            elif motion_only:
                original_group = self.source.u((source[0]['pointer'] & MASK) + 0xc)
                self.put(event, 0xc, '<I', self.motion_evolution(original_group, name + '/' + item['template_particle']))
            # All 1,074 events in the input's 407 effect timelines store their
            # own zero-based timeline index at +0x1c. Reindex merged timelines.
            self.put(event, 0x1c, '<i', len(event_ptrs))
            en, ep = item['emitter']
            pn, pp = item['particle']
            for dictionary, dn, dp in [('particles', pn, pp), ('emitters', en, ep)]:
                known = dict(self.source.dictionaries[dictionary]) | self.additions[dictionary]
                need(known.get(joaat(dn)) == dp, 'Event name/reference mismatch')
            if ep in self.emitter_refcounts:
                self.emitter_refcounts[ep] += 1
                self.put(ep, 4, '<I', self.emitter_refcounts[ep])
            if pp in self.particle_refcounts:
                self.particle_refcounts[pp] += 1
                self.put(pp, 4, '<I', self.particle_refcounts[pp])
            self.put(event, 0x40, '<4I', self.string(en), self.string(pn), ep, pp)
            event_ptrs.append(event)
        if event_ptrs:
            array = self.va.add(struct.pack('<' + 'I' * len(event_ptrs), *event_ptrs), 'events/' + name)
        else:
            array = 0
        self.put(pointer, 0x130, '<IHH', array, len(event_ptrs), len(event_ptrs))
        if replace_existing:
            need(self.source.lookup('effects', name) == template, 'Replacement must retain its original name')
            self.replacements['effects'][joaat(name)] = pointer
        else:
            self.add_named('effects', name, pointer)
        self.operations.append({'op': 'effect', 'name': name, 'template': template_name,
                                'event_count': len(event_ptrs), 'remove_evolution': remove_evolution, 'motion_only': motion_only, 'duration': duration,
                                'replace_existing': replace_existing, 'pointer': hex(pointer)})
        return pointer

    def finish(self):
        changed_slots = []
        for name, slot in SLOTS.items():
            additions, replacements = self.additions[name], self.replacements[name]
            if not additions and not replacements:
                continue
            rows = dict(self.source.dictionaries[name])
            need(all(h in rows for h in replacements), 'Missing dictionary replacement key')
            rows.update(replacements)
            rows.update(additions)
            rows = sorted(rows.items())
            need(len(rows) <= 8192, 'Dictionary count outside bounded range')
            hp = self.va.add(struct.pack('<' + 'I' * len(rows), *(x[0] for x in rows)), 'dictionary-hashes/' + name)
            pp = self.va.add(struct.pack('<' + 'I' * len(rows), *(x[1] for x in rows)), 'dictionary-pointers/' + name)
            original_dict = self.source.u(slot)
            new_dict = self.clone(original_dict, 32, 'dictionary/' + name)
            self.put(new_dict, 16, '<IHHIHH', hp, len(rows), len(rows), pp, len(rows), len(rows))
            # Root PtxList contains direct dictionary pointers, not pgBase.
            struct.pack_into('<I', self.v, slot, new_dict)
            self.allow_prefix.update(range(slot, slot + 4))
            changed_slots.append(slot)
        if not changed_slots:
            return self.source.raw, {'no_op': True, 'sha256': sha(self.source.raw)}
        flags = self.source.rsc.flags
        new_flags = flags
        segments = []
        for arena, shift, eshift in [(self.va, 0, 11), (self.pa, 15, 26)]:
            exponent = (flags >> eshift) & 15
            unit = 256 << exponent
            # Keep the original native exponent. Full large pages avoid any
            # accidental tail-page split of an appended object.
            count = math.ceil(len(arena.data) / (unit * 16)) * 16
            need(count <= 0x7ff, 'Resource growth exceeds native page count')
            size = count * unit
            arena.data.extend(bytes(size - len(arena.data)))
            mask = (0x7ff << shift)
            new_flags = (new_flags & ~mask) | (count << shift)
            segments.append(bytes(arena.data))
        out = struct.pack('<4sII', b'RSC\x05', 0x24, new_flags) + zlib.compress(b''.join(segments), 9)
        report = self.verify(out)
        report.update({'operations': self.operations, 'new_spans': self.va.spans + self.pa.spans,
                       'original_sha256': sha(self.source.raw), 'candidate_sha256': sha(out),
                       'original_flags': hex(flags), 'candidate_flags': hex(new_flags),
                       'changed_root_slots': changed_slots})
        return out, report

    def verify(self, raw):
        current = View(raw)
        old = self.source
        prefix_changes = [i for i, (a, b) in enumerate(zip(old.v, current.v)) if a != b]
        need(all(i in self.allow_prefix for i in prefix_changes), 'Existing virtual record bytes changed')
        need(current.p[:len(old.p)] == old.p, 'Existing physical bytes changed')
        for physical in (False, True):
            before = pages(old.rsc.flags, physical)
            after = pages(current.rsc.flags, physical)
            need(all(any(a <= lo and hi <= b for a, b in after) for lo, hi in before),
                 'Native page resize split an existing resource page')
        for arena in (self.va, self.pa):
            for span in arena.spans:
                pointer = int(span['pointer'], 16)
                current.read(pointer, span['bytes'], span['label'])
                offset = pointer & MASK
                need(any(lo <= offset and offset + span['bytes'] <= hi for lo, hi in pages(current.rsc.flags, pointer >> 28 == 6)),
                     'New record crosses a native resource page: ' + span['label'])
        for name in SLOTS:
            wanted = dict(old.dictionaries[name]) | self.replacements[name] | self.additions[name]
            need(current.dictionaries[name] == sorted(wanted.items()), 'Existing dictionary entry changed/lost: ' + name)
        # Independent maintained parser follows new texture/drawable records.
        textures = read_rsc5_texture_dictionary(current.rsc, current.u(0))
        texture_map = {x.name: x for x in textures.textures}
        reader = _WdrReader(current.rsc)
        for op in self.operations:
            if op['op'] == 'texture':
                texture = texture_map[op['name']]
                need(sha(texture.data) == op['pixel_sha256'], 'Imported texture data changed')
            elif op['op'] == 'drawable':
                dp = current.lookup('drawables', op['name'])
                drawable = reader.parse_drawable(dp, has_lights=False)
                original = _WdrReader(old.rsc).parse_drawable(old.lookup('drawables', op['template']), has_lights=False)
                original_pointer = old.lookup('drawables', op['template'])
                # Source unused bbox.w words include NaN payloads. Compare their
                # exact bytes along with every bound, distance and bucket mask.
                need(current.read(dp + 16, 48) == old.read(original_pointer + 16, 48) and current.read(dp + 80, 48) == old.read(original_pointer + 80, 48), 'Drawable physical bounds/material bucket changed')
                for new_lod, old_lod in zip(drawable.lods, original.lods):
                    if old_lod is None:
                        need(new_lod is None, 'Unexpected new LOD')
                        continue
                    for new_geo, old_geo in zip(new_lod.geometries, old_lod.geometries):
                        need(new_geo.index_buffer.indices == old_geo.index_buffer.indices, 'Triangle indices changed')
                        a, b = new_geo.vertex_buffer, old_geo.vertex_buffer
                        need(a.stride == b.stride and a.vertex_count == b.vertex_count, 'Vertex shape changed')
                        actual_a = current.actual_vertices(a._pointer)
                        actual_b = old.actual_vertices(b._pointer)
                        for j in range(a.vertex_count):
                            need(actual_a[j * a.stride:j * a.stride + 28] == actual_b[j * b.stride:j * b.stride + 28], 'Position/normal/color bytes changed')
                        refs = [p.texture.name for shader in drawable.shader_group.shaders for p in shader.parameters if p.texture]
                        expected_name = current.text(current.u((int(op['texture_pointer'], 16) & MASK) + 20))
                        need(refs == [expected_name], 'New drawable texture did not resolve')
            elif op['op'] == 'particle':
                pairs = current.drawable_pairs(op['name'])
                need([x[0] for x in pairs] == op['drawables'], 'Particle drawable selection changed')
            elif op['op'] == 'motion_evolution':
                summary = current.evolution_summary(int(op['pointer'], 16))
                source_summary = old.evolution_summary(int(op['source'], 16))
                need([e['name'] for e in summary['evolutions']] == [e['name'] for e in source_summary['evolutions']], 'Evolution names/order changed')
                for evo, source_evo in zip(summary['evolutions'], source_summary['evolutions']):
                    for category, (plist, source_plist) in enumerate(zip(evo['lists'], source_evo['lists'])):
                        if not op['motion_only'] or (evo['name'] == 'wind' and category == 3):
                            simplified = lambda row: {'category': row['category'], 'indices': row['indices'], 'properties': [{k: v for k, v in p.items() if k != 'pointer'} for p in row['properties']]}
                            need(simplified(plist) == simplified(source_plist), 'Source wind particle motion curves changed')
                        else:
                            need(plist['indices'] == 'ff' * 40 and not plist['properties'], 'Emitter/domain/nonwind evolution override remains')
            elif op['op'] == 'effect':
                events = current.events(op['name'])
                need(len(events) == op['event_count'], 'Effect event count changed')
                ep = current.lookup('effects', op['name'])
                need(current.u((ep & MASK) + 0x138) == ep, 'New effect timeline self-reference is wrong')
                for i, event in enumerate(events):
                    need(current.u((event['pointer'] & MASK) + 0x1c) == i, 'New event stored index differs from timeline index')
        return {'static_verification': 'PASS', 'scope': 'Binary, typed graph, original-record retention and resource-page safety; not engine/gameplay certification.',
                'original_virtual_prefix_bytes': len(old.v), 'original_physical_prefix_bytes': len(old.p),
                'changed_prefix_bytes': prefix_changes,
                'dictionary_counts': {name: {'before': len(old.dictionaries[name]), 'after': len(current.dictionaries[name])} for name in SLOTS},
                'virtual_bytes': len(current.v), 'physical_bytes': len(current.p)}


def write_new(path, data):
    path = Path(path).resolve()
    owner = Path(__file__).resolve().parents[2]
    need(not path.is_relative_to(owner), 'Choose an explicit output outside the source snapshot')
    need(not path.exists(), 'Refusing to overwrite output')
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('xb') as stream:
        stream.write(data)


if __name__ == '__main__':
    raise SystemExit('Import Writer/View through the task recipe; there is no game-file editing CLI.')
