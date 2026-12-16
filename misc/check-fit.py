#!/usr/bin/env python3
#
# Check every image hash of a FIT the way mainline U-Boot SPL reads it:
# external data at data-position (from the start of the FIT), or at
# data-offset from the 4-byte aligned end of the FIT's device tree.
#
# Usage: check-fit.py IMAGE [OFFSET] [--bl31 ADDR] [--bl33 ADDR]
#                      [--reserve START:END ...]
#
# OFFSET is where the FIT starts in IMAGE (default 0).  Exits non-zero when
# a hash fails, when the entry points the SPL would hand to BL31 and BL33
# (common/spl/spl_fit.c and spl_atf.c) are not the expected ones, or when
# two loaded images, or an image and a reserved range, overlap.
#
import argparse
import hashlib
import struct
import sys

import libfdt


def u32(fit, node, name):
    v = fit.getprop(node, name, quiet=(libfdt.NOTFOUND,))
    return None if isinstance(v, int) else v.as_uint32()


def strprop(fit, node, name):
    v = fit.getprop(node, name, quiet=(libfdt.NOTFOUND,))
    return None if isinstance(v, int) else v.as_str()


def handoff(fit, sizes, args):
    """Entry points and load ranges the way mainline SPL computes them."""
    bad = 0
    images = fit.path_offset("/images")
    confs = fit.path_offset("/configurations")
    conf = fit.subnode_offset(confs, strprop(fit, confs, "default"))
    node = lambda n: fit.subnode_offset(images, n)
    firmware = strprop(fit, conf, "firmware")
    loadables = [x for x in bytes(fit.getprop(conf, "loadables")).decode().split("\0") if x]

    entry = u32(fit, node(firmware), "entry")
    for name in loadables:
        if entry is None and name != firmware:
            entry = u32(fit, node(name), "entry")
    if entry is None:
        entry = u32(fit, node(firmware), "load")

    ranges = []
    bl33 = None
    bl33_end = None
    for name in [firmware] + [x for x in loadables if x != firmware]:
        n = node(name)
        load = u32(fit, n, "load")
        ranges.append((load, load + sizes[name], name))
        if strprop(fit, n, "os") == "u-boot" and bl33 is None:
            bl33 = u32(fit, n, "entry")
            bl33 = load if bl33 is None else bl33
            bl33_end = load + sizes[name]
    fdt = strprop(fit, conf, "fdt")
    if fdt and bl33_end is not None:
        start = (bl33_end + 7) & ~7
        ranges.append((start, start + sizes[fdt], fdt + " (appended after BL33)"))
    for r in args.reserve:
        a, b = (int(x, 0) for x in r.split(":"))
        ranges.append((a, b, "reserved " + r))

    print(f"  BL31 entry {entry:#x}, BL33 entry {bl33 if bl33 is None else hex(bl33)}")
    if args.bl31 is not None and entry != int(args.bl31, 0):
        print(f"  BL31 entry should be {args.bl31}")
        bad += 1
    if args.bl33 is not None and bl33 != int(args.bl33, 0):
        print(f"  BL33 entry should be {args.bl33}")
        bad += 1
    ranges.sort()
    for (a0, a1, an), (b0, b1, bn) in zip(ranges, ranges[1:]):
        if b0 < a1:
            print(f"  overlap: {an} {a0:#x}..{a1:#x} and {bn} {b0:#x}..{b1:#x}")
            bad += 1
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("offset", nargs="?", default="0")
    ap.add_argument("--bl31")
    ap.add_argument("--bl33")
    ap.add_argument("--reserve", action="append", default=[])
    args = ap.parse_args()
    path = args.image
    base = int(args.offset, 0)
    sizes = {}
    with open(path, "rb") as f:
        f.seek(base)
        head = f.read(64 * 1024)
        if struct.unpack(">I", head[0:4])[0] != 0xD00DFEED:
            sys.exit(f"{path}@{base:#x}: no FIT")
        total = struct.unpack(">I", head[4:8])[0]
        fit = libfdt.Fdt(head[:total])
        images = fit.path_offset("/images")
        bad = 0
        node = fit.first_subnode(images)
        while True:
            name = fit.get_name(node)
            props = {}
            for p in ("data-position", "data-offset", "data-size"):
                v = fit.getprop(node, p, quiet=(libfdt.NOTFOUND,))
                if not isinstance(v, int):
                    props[p] = v.as_uint32()
            if "data-size" in props:
                if "data-position" in props:
                    start = props["data-position"]
                else:
                    start = ((total + 3) & ~3) + props["data-offset"]
                f.seek(base + start)
                data = f.read(props["data-size"])
            else:
                data = bytes(fit.getprop(node, "data"))
            sizes[name] = len(data)
            h = fit.subnode_offset(node, "hash", quiet=(libfdt.NOTFOUND,))
            if h < 0:
                print(f"  {name:10s} no hash (not checked)")
            else:
                algo = fit.getprop(h, "algo").as_str()
                want = bytes(fit.getprop(h, "value"))
                got = hashlib.new(algo.replace("-", ""), data).digest()
                ok = got == want
                bad += not ok
                print(f"  {name:10s} {algo} {'OK' if ok else 'MISMATCH'}")
            node = fit.next_subnode(node, quiet=(libfdt.NOTFOUND,))
            if node < 0:
                break
    if bad:
        sys.exit(f"{path}: {bad} image hash(es) do not match")
    if handoff(fit, sizes, args):
        sys.exit(f"{path}: the SPL hand-off is wrong")


if __name__ == "__main__":
    main()
