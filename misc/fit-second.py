#!/usr/bin/env python3
#
# A second header for the firmware FIT, for an SPL that loads a second copy
# when the first FIT does not load (misc/uboot-patches,
# SPL_ROCKCHIP_FIT_FALLBACK).
#
# The firmware FIT is updated by writing over it; if the power goes during
# that write nothing is left to start.  An updater therefore writes a copy
# of the FIT's images to another place first.  This header is what makes
# that copy a FIT: the same configuration, every image by data-position
# (bytes from the header's first byte, where the copy will lie), a SHA-256
# on every image, and "nvdata" pointing at the one UEFI variable store.
# The header has to lie below everything it names: a FIT's positions are
# unsigned.
#
# Only the header goes into the image.  The copy of the images (the body)
# is written by the updater, first; without it the hashes fail and the
# second FIT is never used.
#
#   fit-second.py make  IMAGE --fit S --header S --body S --store S
#       put the header into IMAGE at sector --header (the file grows to it)
#   fit-second.py check IMAGE --fit S --header S --body S --store S
#       check the header in IMAGE against the first FIT in IMAGE
#   fit-second.py body  IMAGE --fit S --out FILE
#       write the body, for sector --body of the medium, to FILE
#
# All sectors are 512 bytes, counted from the start of the medium (IMAGE
# starts at sector 0).
#
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
import argparse
import hashlib
import struct
import sys

SEC = 512
HEADER_BYTES = 8 * SEC


def be32(b, o):
    return struct.unpack_from('>I', b, o)[0]


def fdt_parse(blob):
    """A flattened device tree as [name, [[property, bytes]], [children]]."""
    if len(blob) < 40 or be32(blob, 0) != 0xd00dfeed:
        raise ValueError('no FIT at this sector (no device tree magic)')
    total, off_struct, off_strings = be32(blob, 4), be32(blob, 8), be32(blob, 12)
    if total > len(blob) or off_struct >= total or off_strings >= total:
        raise ValueError('device tree header out of range')
    p, stack, root = off_struct, [], None
    while True:
        tok = be32(blob, p)
        p += 4
        if tok == 1:
            e = blob.index(b'\0', p)
            node = [bytes(blob[p:e]).decode(), [], []]
            if stack:
                stack[-1][2].append(node)
            else:
                root = node
            stack.append(node)
            p = (e + 4) & ~3
        elif tok == 2:
            stack.pop()
        elif tok == 3:
            ln, nameoff = be32(blob, p), be32(blob, p + 4)
            p += 8
            e = blob.index(b'\0', off_strings + nameoff)
            stack[-1][1].append([bytes(blob[off_strings + nameoff:e]).decode(), bytes(blob[p:p + ln])])
            p = (p + ln + 3) & ~3
        elif tok == 4:
            pass
        elif tok == 9:
            return root
        else:
            raise ValueError('bad device tree token')


def fdt_build(root, size):
    """Flatten a tree again, padded to `size` bytes."""
    strings, at, out = bytearray(), {}, bytearray()

    def emit(node):
        out.extend(struct.pack('>I', 1) + node[0].encode() + b'\0')
        out.extend(bytes(-len(out) % 4))
        for name, val in node[1]:
            if name not in at:
                at[name] = len(strings)
                strings.extend(name.encode() + b'\0')
            out.extend(struct.pack('>III', 3, len(val), at[name]) + val)
            out.extend(bytes(-len(out) % 4))
        for c in node[2]:
            emit(c)
        out.extend(struct.pack('>I', 2))

    emit(root)
    out.extend(struct.pack('>I', 9))
    off_struct = 40 + 16
    off_strings = off_struct + len(out)
    total = off_strings + len(strings)
    if total > size:
        raise ValueError('the second header does not fit %d bytes' % size)
    hdr = struct.pack('>10I', 0xd00dfeed, size, off_struct, off_strings, 40, 17, 16, 0, len(strings), len(out))
    return bytes(hdr + bytes(16) + out + strings + bytes(size - total))


def child(node, name):
    return next((c for c in node[2] if c[0] == name), None)


def prop(node, name):
    return next((v for n, v in node[1] if n == name), None)


def setprop(node, name, val):
    for p in node[1]:
        if p[0] == name:
            p[1] = val
            return
    node[1].append([name, val])


def strings(v):
    return [s.decode() for s in v.split(b'\0') if s] if v else []


def first_fit(img, fit):
    """The first FIT in the image: its tree, and where its external data starts."""
    base = fit * SEC
    total = be32(img, base + 4)
    root = fdt_parse(img[base:base + total])
    return root, base + ((total + 3) & ~3)      # U-Boot: data-offset counts from the 4-byte aligned end


def loaded(root):
    confs = child(root, 'configurations')
    conf = child(confs, strings(prop(confs, 'default'))[0])
    return strings(prop(conf, 'firmware')) + strings(prop(conf, 'loadables')) + strings(prop(conf, 'fdt'))


def body_range(img, a):
    """Bytes of the image that the body is: from the end of the first FIT's header to the end of its last image."""
    root, ext = first_fit(img, a.fit)
    assert ext % SEC == 0, 'the first FIT header does not end on a sector (mkimage -B 0x200)'
    end = ext
    for node in child(root, 'images')[2]:
        off, size = prop(node, 'data-offset'), prop(node, 'data-size')
        if off is not None and size is not None:
            end = max(end, ext + be32(off, 0) + be32(size, 0))
    return ext, (end + SEC - 1) // SEC * SEC


def make(img, a):
    root, ext = first_fit(img, a.fit)
    shift = (a.body - a.header) * SEC
    for node in child(root, 'images')[2]:
        off, size = prop(node, 'data-offset'), prop(node, 'data-size')
        if off is None:
            # nvdata: no data of its own, the store at a fixed place of the medium
            if prop(node, 'data-position') is None:
                raise ValueError('image %s has neither data-offset nor data-position' % node[0])
            store = a.fit * SEC + be32(prop(node, 'data-position'), 0)
            if store != a.store * SEC:
                raise ValueError('image %s is at sector %d of the medium, not at the store (%d)' % (node[0], store // SEC, a.store))
            setprop(node, 'data-position', struct.pack('>I', (a.store - a.header) * SEC))
            continue
        data = img[ext + be32(off, 0):ext + be32(off, 0) + be32(size, 0)]
        if len(data) != be32(size, 0):
            raise ValueError('image %s runs past the end of the file' % node[0])
        node[1][:] = [p for p in node[1] if p[0] != 'data-offset']
        setprop(node, 'data-position', struct.pack('>I', shift + be32(off, 0)))
        hashes = [c for c in node[2] if c[0].startswith('hash')]
        if not hashes:
            node[2].append(['hash', [['value', hashlib.sha256(data).digest()], ['algo', b'sha256\0']], []])
    return fdt_build(root, HEADER_BYTES)


def check(img, a):
    """Read the second header the way the SPL does and hold it against the first FIT's bytes."""
    hdr = img[a.header * SEC:a.header * SEC + HEADER_BYTES]
    root = fdt_parse(hdr)
    ext, end = body_range(img, a)
    if a.header * SEC + HEADER_BYTES > a.store * SEC:
        raise ValueError('the header reaches the store')
    if not (a.header < a.store < a.body):
        raise ValueError('the header has to lie below the store, and the body behind it')
    names = loaded(root)
    if names != loaded(first_fit(img, a.fit)[0]):
        raise ValueError('the two FITs load different images')
    seen = 0
    for node in child(root, 'images')[2]:
        if node[0] not in names:
            continue
        pos, size = prop(node, 'data-position'), prop(node, 'data-size')
        if pos is None or size is None or prop(node, 'data-offset') is not None or prop(node, 'data') is not None:
            raise ValueError('image %s is not named by data-position alone' % node[0])
        at = a.header * SEC + be32(pos, 0)          # on the medium
        if not [c for c in node[2] if c[0].startswith('hash')]:
            if at != a.store * SEC:
                raise ValueError('image %s has no hash and is not the store' % node[0])
            continue
        back = at - a.body * SEC + ext               # the same bytes in the first FIT
        if not (ext <= back and back + be32(size, 0) <= end):
            raise ValueError('image %s lies outside the body' % node[0])
        data = img[back:back + be32(size, 0)]
        for h in node[2]:
            if h[0].startswith('hash'):
                if strings(prop(h, 'algo')) != ['sha256'] or hashlib.sha256(data).digest() != prop(h, 'value'):
                    raise ValueError('the hash of image %s does not match' % node[0])
        seen += 1
    return seen, (end - ext) // SEC


def main():
    ap = argparse.ArgumentParser(description='A second header for the firmware FIT (see the top of this file).')
    ap.add_argument('what', choices=('make', 'check', 'body'))
    ap.add_argument('image')
    ap.add_argument('--out', help='file for the body')
    ap.add_argument('--fit', type=int, required=True, help='sector of the first FIT')
    ap.add_argument('--header', type=int, help='sector of the second header')
    ap.add_argument('--body', type=int, help='sector the copy of the images will lie at')
    ap.add_argument('--store', type=int, help='sector of the UEFI variable store')
    a = ap.parse_args()
    img = bytearray(open(a.image, 'rb').read())
    try:
        if a.what == 'body':
            if not a.out:
                ap.error('--out is needed')
            ext, end = body_range(img, a)
            open(a.out, 'wb').write(img[ext:end])
            print('%s: sectors %d..%d of the image, %d sectors' % (a.out, ext // SEC, end // SEC - 1, (end - ext) // SEC))
            return
        if None in (a.header, a.body, a.store):
            ap.error('--header, --body and --store are needed')
        if not (a.header + HEADER_BYTES // SEC <= a.store < a.body):
            raise ValueError('the header has to lie below the store, and the body behind it')
        if a.what == 'make':
            ext, end = body_range(img, a)
            if end > a.header * SEC:
                raise ValueError('the first FIT runs to sector %d, into the second header at %d' % (end // SEC, a.header))
            hdr = make(img, a)
            img.extend(bytes(max(0, (a.header * SEC + HEADER_BYTES) - len(img))))
            img[a.header * SEC:a.header * SEC + HEADER_BYTES] = hdr
            open(a.image, 'wb').write(img)
        n, sectors = check(img, a)
        print('second FIT header at sector %d: %d images with a SHA-256, the store at %d; its body is sectors %d..%d of the image, for sector %d (%d sectors)'
              % (a.header, n, a.store, body_range(img, a)[0] // SEC, body_range(img, a)[1] // SEC - 1, a.body, sectors))
    except (ValueError, AssertionError, struct.error) as e:
        sys.exit('fit-second.py: %s' % e)


if __name__ == '__main__':
    main()
