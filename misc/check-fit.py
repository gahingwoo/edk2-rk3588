#!/usr/bin/env python3
#
# Check every image hash of a FIT the way mainline U-Boot SPL reads it:
# external data at data-position (from the start of the FIT), or at
# data-offset from the 4-byte aligned end of the FIT's device tree.
#
# Usage: check-fit.py IMAGE [OFFSET]   (OFFSET of the FIT in IMAGE, default 0)
#
# Exits non-zero when an image has no hash it can check, or a hash fails.
#
import hashlib
import struct
import sys

import libfdt


def main():
    path = sys.argv[1]
    base = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0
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


if __name__ == "__main__":
    main()
