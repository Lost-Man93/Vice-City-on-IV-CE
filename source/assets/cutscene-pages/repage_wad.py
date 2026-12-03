"""Lossless 2 MiB virtual-page layout for the two inspected destruction WADs.

No quality conversion, channel conversion, general allocator changes or install.
The supported input hashes and native composite-channel containment are guarded.
"""
from pathlib import Path
import collections
import hashlib
import struct
import sys
import zlib

sys.dont_write_bytecode = True
import fourfury as ff
assert ff.__version__ == '0.13.3'

def resource_pages(flags, physical=False):
    count = ((flags >> 15) if physical else flags) & 0x7ff
    exponent = ((flags >> 26) if physical else (flags >> 11)) & 15
    unit = 256 << exponent
    sizes = [16 * unit] * (count >> 4) + [unit * n for n in (8, 4, 2, 1) if count & n]
    start, result = 0, []
    for size in sizes:
        result.append((start, start + size))
        start += size
    return result

MASK = 0x0fffffff
PAGE = 2 * 1048576
EXPECTED = {
    'destr1.wad': 'bfdcc21e89c81ad457f9e6656518c371d672bed405765bc88b180285f0a4942a',
    'destr2.wad': 'eea535dd3a624dae88ec012c909c395269db7e4273ebcb18935d168a30c574b7',
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def repage(raw, name):
    assert sha(raw) == EXPECTED[name], ('unreviewed input', name)
    doc = ff.load_wad(raw)
    rs = doc.resource
    assert rs.version == 1 and not rs.physical_data
    v = rs.virtual_data
    assert len(v) % PAGE == 0
    exponent = 9
    count = len(v) // (256 << exponent)
    assert count <= 2047
    flags = (rs.flags & ~0x7fff) | (exponent << 11) | count
    pages = resource_pages(flags)
    assert all(z-a == PAGE for a, z in pages)
    spans, pointer_fields = [], {}

    def span(offset, size, label):
        assert 0 <= offset < len(v) and 0 < size <= len(v)-offset, (label, offset, size)
        spans.append((offset, size, label))

    def link(field):
        value = struct.unpack_from('<I', v, field)[0]
        if value:
            assert value >> 28 == 5, (hex(field), hex(value))
            assert 0 <= (value & MASK) < len(v)
        assert pointer_fields.setdefault(field, value) == value
        return value & MASK if value else None

    def array(header, element_size, label, pointers=False):
        pointer, length, capacity = struct.unpack_from('<IHH', v, header)
        link(header)
        assert length == capacity and capacity > 0, (label, length, capacity)
        offset = pointer & MASK
        span(offset, capacity * element_size, label)
        if pointers:
            for i in range(length):
                link(offset+i*4)
        return offset, length

    span(0, 32, 'dictionary')
    blockmap = link(4)
    assert v[blockmap:blockmap+4] == bytes(4)
    assert v[blockmap+4:blockmap+0x210] == bytes([0xcd]) * (0x210-4)
    span(blockmap, 0x210, 'blockmap placeholder')
    array(16, 4, 'dictionary hashes')
    array(24, 4, 'dictionary animation pointers', True)
    channels, chunks, tracks = {}, {}, {}
    for entry in doc.entries:
        anim = entry.animation
        a = anim.pointer & MASK
        span(a, 32, 'animation record')
        array(a+20, 4, 'animation track pointers', True)
        text = link(a+28)
        assert text is not None
        end = v.index(b'\0', text)
        span(text, end-text+1, 'animation name')
        for track in anim.tracks:
            tracks[track.pointer] = track
            t = track.pointer & MASK
            span(t, 16, 'track group')
            array(t, 4, 'track chunk pointers', True)
            for chunk in track.chunks:
                chunks[chunk.pointer] = chunk
                c = chunk.pointer & MASK
                span(c, 24, 'chunk record')
                for position in (4, 8, 12, 16):
                    link(c+position)
                channels.update({channel.pointer: channel for channel in chunk.channels})

    opaque = []
    for channel in channels.values():
        at = channel.pointer & MASK
        kind = channel.channel_type_name
        if kind in {'RAW_FLOAT', 'RAW_INT'}:
            span(at, 16, 'raw channel record')
            pos, count = array(at+8, 4, 'raw channel payload')
            assert v[pos:pos+count*4] == channel._raw_data
        elif kind in {'STATIC_FLOAT', 'STATIC_INT'}:
            span(at, 12, 'static scalar channel')
        elif kind in {'STATIC_VECTOR3', 'STATIC_QUATERNION'}:
            span(at, 12, 'static vector channel')
            pos = link(at+8)
            span(pos, 12 if kind == 'STATIC_VECTOR3' else 16, 'static vector payload')
        elif kind in {'VECTOR3', 'QUATERNION'}:
            # The pinned parser does not evaluate these native composite channels.
            # Preserve their whole original final 2 MiB region, without relocation.
            assert name == 'destr2.wad'
            lo, hi = 6*1048576, 8*1048576
            span(at, 16, 'native composite channel header')
            pos, count = array(at+8, 16, 'native composite payload upper bound')
            assert lo <= at and at+16 <= hi
            assert lo <= pos and pos+count*16 <= hi
            opaque.append((lo, hi))
        else:
            raise AssertionError(('unreviewed channel type', kind))
    opaque = sorted(set(opaque))
    if name == 'destr2.wad':
        assert sum(not c.is_supported for c in channels.values()) == 78
        assert opaque == [(6*1048576, 8*1048576)]
    for a, z in opaque:
        span(a, z-a, 'opaque native channel region')

    def inside(a, n, page_list):
        return any(lo <= a and a+n <= hi for lo, hi in page_list)

    assert all(inside(a, n, resource_pages(rs.flags)) for a, n, _ in spans)
    cross = sorted({(a, n, label) for a, n, label in spans if not inside(a, n, pages)})
    expected_crossings = 5 if name == 'destr1.wad' else 3
    assert len(cross) == expected_crossings, cross
    assert all(label in {'raw channel payload', 'chunk record'} for _, _, label in cross)
    merged = []
    for a, z in sorted((a, a+n) for a, n, _ in spans):
        if merged and a <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], z)
        else:
            merged.append([a, z])
    gaps = [(merged[i][1], merged[i+1][0]) for i in range(len(merged)-1)
            if merged[i+1][0] - merged[i][1] > 10000]
    gaps = [(a, z) for a, z in gaps if v[a:z] == bytes([0xcd])*(z-a)]
    assert gaps
    gap_a, gap_z = max(gaps, key=lambda pair: pair[1]-pair[0])
    cursor = (gap_a+15)&~15
    relocations = []
    for a, n, label in cross:
        if not inside(cursor, n, pages):
            cursor = ((cursor//PAGE)+1)*PAGE
        assert cursor+n <= gap_z and inside(cursor, n, pages)
        relocations.append(dict(old_offset=a, new_offset=cursor, bytes=n, label=label,
                                payload_sha256=sha(v[a:a+n])))
        cursor = (cursor+n+15)&~15

    def translate(a):
        for r in relocations:
            if r['old_offset'] <= a < r['old_offset']+r['bytes']:
                return r['new_offset'] + a-r['old_offset']
        return a

    rebuilt_v = bytearray(v)
    allowed, references = set(), []
    for r in relocations:
        a, z, n = r['old_offset'], r['new_offset'], r['bytes']
        rebuilt_v[z:z+n] = v[a:a+n]
        allowed.update(range(z, z+n))
        refs = [field for field, value in pointer_fields.items() if value and (value&MASK) == a]
        assert refs, ('no owning reference', r)
        r['owning_pointer_fields'] = refs
    for field, value in sorted(pointer_fields.items()):
        if value:
            target = 0x50000000 + translate(value&MASK)
            new_field = translate(field)
            if target != value:
                struct.pack_into('<I', rebuilt_v, new_field, target)
                allowed.update(range(new_field, new_field+4))
                references.append(dict(field=field, new_field=new_field,
                                       before=hex(value), after=hex(target)))
    assert all(x == y or i in allowed for i, (x, y) in enumerate(zip(v, rebuilt_v, strict=True)))
    for a, z in opaque:
        assert rebuilt_v[a:z] == v[a:z]
    assert all(inside(a if label == 'opaque native channel region' else translate(a), n, pages)
               for a, n, label in spans)
    out = struct.pack('<4sII', b'RSC\x05', rs.version, flags) + zlib.compress(rebuilt_v, 9)
    new_doc = ff.load_wad(out)
    assert doc.entries == new_doc.entries
    assert doc.validate() == new_doc.validate()
    before_channels = [c for e in doc.entries for t in e.animation.tracks for k in t.chunks for c in k.channels]
    after_channels = [c for e in new_doc.entries for t in e.animation.tracks for k in t.chunks for c in k.channels]
    assert len(before_channels) == len(after_channels)
    for a, z in zip(before_channels, after_channels, strict=True):
        assert a.header_bytes == z.header_bytes
        assert a._raw_data == z._raw_data
        assert a._raw_count == z._raw_count and a.vector == z.vector
    return out, dict(name=name, before_sha256=sha(raw), after_sha256=sha(out),
                     before_bytes=len(raw), after_bytes=len(out),
                     before_flags=hex(rs.flags), after_flags=hex(flags),
                     virtual_bytes=len(v), physical_bytes=0,
                     before_virtual_pages=[z-a for a, z in resource_pages(rs.flags)],
                     after_virtual_pages=[z-a for a, z in pages],
                     relocated=relocations, changed_pointer_fields=references,
                     spans=len(spans), remaining_page_crossings=0,
                     parsed_animations_exact=True, raw_channel_data_bit_exact=True,
                     native_composite_regions_exact=opaque,
                     validation_errors=sum(i.severity.value=='error' for i in new_doc.validate()),
                     preserved_unsupported_channel_warnings=sum(not c.is_supported for c in channels.values()),
                     animation_count=len(doc.entries), channels=len(channels),
                     scope='Serialized structures and payloads preserved; playback remains a user test.')
