#!/usr/bin/env python3
#
# The "nvdata" image of uefi_rk3588.its has no data of its own: it points
# (data-position) at the NV variable store, which sits at a fixed place in
# the flash image and is written back there by RkFvbDxe.  Rockchip's mkimage
# takes such a node; mainline mkimage refuses an image without data.  For a
# mainline SPL the FIT is therefore built without the node and the node is
# put back afterwards, inside the padding mkimage -B leaves in the tree, so
# the tree size and every data-offset stay as mkimage wrote them.
#
#   fit-nvdata.py strip IN.its OUT.its   copy IN.its without nvdata
#   fit-nvdata.py add   IN.its FIT.itb   add IN.its's nvdata node to FIT.itb
#
import re
import struct
import sys

import libfdt

NODE_RE = re.compile(r"^\t\tnvdata \{\n.*?^\t\t\};\n", re.S | re.M)


def nvdata_props(its):
    m = NODE_RE.search(its)
    if not m:
        sys.exit("no nvdata node in the .its")
    body = m.group(0)
    num = lambda p: int(re.search(p + r"\s*=\s*<\s*(0x[0-9a-fA-F]+|\d+)\s*>", body).group(1), 0)
    strp = lambda p: re.search(p + r'\s*=\s*"([^"]*)"', body).group(1)
    return {
        "description": strp("description"),
        "type": strp("type"),
        "arch": strp("arch"),
        "compression": strp("compression"),
        "data-position": num("data-position"),
        "data-size": num("data-size"),
        "load": num("load"),
    }


def strip(src, dst):
    its = open(src).read()
    its, n = NODE_RE.subn("", its)
    its, m = re.subn(r',\s*"nvdata"', "", its)
    if n != 1 or m != 1:
        sys.exit("could not take nvdata out of the .its")
    open(dst, "w").write(its)


def add(src, itb):
    props = nvdata_props(open(src).read())
    blob = bytearray(open(itb, "rb").read())
    total = struct.unpack(">I", blob[4:8])[0]
    fit = libfdt.Fdt(blob[:total])
    images = fit.path_offset("/images")
    node = fit.add_subnode(images, "nvdata")
    for k, v in props.items():
        if isinstance(v, int):
            fit.setprop_u32(node, k, v)
        else:
            fit.setprop_str(node, k, v)
    conf = fit.path_offset("/configurations/" + fit.getprop(fit.path_offset("/configurations"), "default").as_str())
    loadables = bytes(fit.getprop(conf, "loadables"))
    fit.setprop(conf, "loadables", loadables + b"nvdata\0")
    out = fit.as_bytearray()
    if len(out) != total or fit.totalsize() != total:
        sys.exit("adding nvdata changed the size of the FIT tree")
    blob[:total] = out
    open(itb, "wb").write(blob)


if __name__ == "__main__":
    {"strip": strip, "add": add}[sys.argv[1]](sys.argv[2], sys.argv[3])
