#!/usr/bin/env python3
#
# misc/fit-second.py on a small FIT made here: the second header has to name
# the same images, by data-position, where the copy will lie; every hash has
# to hold on a medium that has the copy; the store has to be the one store;
# and what must be refused has to be refused.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
import argparse
import hashlib
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, '..', '..', 'misc', 'fit-second.py')
spec = importlib.util.spec_from_file_location('fit_second', TOOL)
fs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fs)

SEC = 512
FIT, HEADER, STORE, BODY = 16, 64, 72, 80       # sectors
STORE_BYTES = 3 * SEC
u32 = lambda v: struct.pack('>I', v)


def first_fit():
    """A FIT as mkimage -E -B 0x200 and fit-nvdata.py leave it: three images with data, one that points at the store."""
    data = {'atf-1': os.urandom(0x1000), 'edk2': os.urandom(0x3000), 'fdt': os.urandom(0x200)}
    images, off = [], 0
    for name, d in data.items():
        images.append([name, [['data-size', u32(len(d))], ['data-offset', u32(off)], ['load', u32(0x40000 + off)]],
                       [['hash', [['value', hashlib.sha256(d).digest()], ['algo', b'sha256\0']], []]]])
        off += len(d)
    images.insert(0, ['nvdata', [['data-position', u32((STORE - FIT) * SEC)], ['data-size', u32(STORE_BYTES)],
                                 ['load', u32(0x7c0000)]], []])
    conf = ['conf', [['firmware', b'atf-1\0'], ['loadables', b'edk2\0nvdata\0'], ['fdt', b'fdt\0']], []]
    root = ['', [['description', b'test\0']], [['images', [], images], ['configurations', [['default', b'conf\0']], [conf]]]]
    hdr = fs.fdt_build(root, 2 * SEC)
    return hdr + b''.join(data.values()), data


def args(**kw):
    a = dict(fit=FIT, header=HEADER, body=BODY, store=STORE)
    a.update(kw)
    return argparse.Namespace(**a)


def cli(what, path, **kw):
    a = vars(args(**kw))
    return subprocess.run([sys.executable, TOOL, what, path] + [x for k, v in a.items() for x in ('--' + k, str(v))],
                          capture_output=True, text=True)


def main():
    fit, data = first_fit()
    img = bytearray(FIT * SEC) + fit
    with tempfile.TemporaryDirectory() as t:
        path = os.path.join(t, 'img')
        open(path, 'wb').write(img)

        r = cli('make', path)
        assert r.returncode == 0, r.stderr
        out = bytearray(open(path, 'rb').read())
        assert len(out) == (HEADER + 8) * SEC, 'the image ends with the second header'
        assert out[:len(img)] == img, 'nothing of the image before the header changed'
        assert cli('check', path).returncode == 0

        # The medium after an updater has copied the body: read the second FIT as the SPL does.
        ext, end = fs.body_range(out, args())
        medium = out + bytes(BODY * SEC - len(out)) + out[ext:end]
        root = fs.fdt_parse(medium[HEADER * SEC:(HEADER + 8) * SEC])
        seen = {}
        for node in fs.child(root, 'images')[2]:
            assert fs.prop(node, 'data-offset') is None and fs.prop(node, 'data') is None, node[0]
            at = HEADER * SEC + fs.be32(fs.prop(node, 'data-position'), 0)
            size = fs.be32(fs.prop(node, 'data-size'), 0)
            seen[node[0]] = at
            if node[0] == 'nvdata':
                assert at == STORE * SEC and size == STORE_BYTES and not node[2], 'nvdata is the one store, without a hash'
                continue
            assert at >= BODY * SEC, node[0] + ' lies in the body'
            assert bytes(medium[at:at + size]) == data[node[0]], node[0] + ' reads back'
            (h,) = [c for c in node[2] if c[0].startswith('hash')]
            assert hashlib.sha256(medium[at:at + size]).digest() == fs.prop(h, 'value'), node[0]
        assert set(seen) == {'nvdata', 'atf-1', 'edk2', 'fdt'}
        assert fs.loaded(root) == ['atf-1', 'edk2', 'nvdata', 'fdt'], 'the same configuration'

        # The body as the tool writes it out.
        body = os.path.join(t, 'body')
        r = subprocess.run([sys.executable, TOOL, 'body', path, '--fit', str(FIT), '--out', body], capture_output=True, text=True)
        assert r.returncode == 0 and open(body, 'rb').read() == bytes(out[ext:end]), r.stderr

        # One byte of an image changed after the header was made: the check fails.
        bad = bytearray(out)
        bad[ext + 0x1800] ^= 1
        open(path, 'wb').write(bad)
        r = cli('check', path)
        assert r.returncode != 0 and 'edk2' in r.stderr, r.stderr

        # Refused: a store that is not where the first FIT has it; a header inside the first FIT;
        # a header above the store.
        for kw in (dict(store=STORE + 1), dict(header=40), dict(header=STORE + 8, body=STORE + 24)):
            open(path, 'wb').write(img)
            r = cli('make', path, **kw)
            assert r.returncode != 0, 'accepted %r' % kw
    print('fit-second.py: header made, read back with the copy in place, 4 refusals')


if __name__ == '__main__':
    main()
