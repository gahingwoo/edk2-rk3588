#!/usr/bin/env bash
#
# TEST IMAGES ONLY, never a release: a released TaishanPi 4M image with another
# DDR init blob in its idblock and nothing else changed.
#
#   misc/ddr-blob-test.sh RELEASED.img DDR.bin OUT.img
#
# The SPL is taken out of the released image and packed again behind DDR.bin.
# With the blob the release has, OUT.img must be the released image to the
# last byte: that is the check that nothing else moves.
#
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
set -euo pipefail
[ $# -eq 3 ] || { sed -n '3,14p' "$0" >&2; exit 2; }
MISC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IN=$1 DDR=$2 OUT=$3
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT

grep -qa 'fwver: v1' "$DDR" || { echo "$DDR is not a DDR init blob" >&2; exit 1; }
# RKNS at sector 64; stages at 0x78, 0x58 bytes each: first sector, sectors
python3 - "$IN" "$W/spl.bin" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
b = 64 * 512
assert d[b:b + 4] == b'RKNS', 'no idblock at sector 64: this wants the image that starts at LBA 0'
first, count = struct.unpack_from('<HH', d, b + 0x78 + 0x58)
open(sys.argv[2], 'wb').write(d[b + first * 512:b + (first + count) * 512])
PY
"$MISC/tools/$(uname -m)/mkimage" -n rk3588 -T rksd -d "$DDR:$W/spl.bin" "$W/idblock.bin" > /dev/null
python3 - "$IN" "$W/idblock.bin" "$OUT" <<'PY'
import struct, sys
d = bytearray(open(sys.argv[1], 'rb').read())
new = open(sys.argv[2], 'rb').read()
b = 64 * 512
def end(x, o):
    f, c = struct.unpack_from('<HH', x, o + 0x78 + 0x58)
    return (f + c) * 512
old_len, new_len = end(d, b), end(new, 0)
new = new[:new_len].ljust(new_len, b'\0')
room = 2047 * 512 - b                       # the Armbian request is at sector 2047
assert new_len <= room, 'the idblock does not fit'
# what lies between the old idblock and the request: only zeros may be covered
assert not any(d[b + old_len:b + max(old_len, new_len)]), 'something follows the idblock'
d[b:b + max(old_len, new_len)] = new.ljust(max(old_len, new_len), b'\0')
open(sys.argv[3], 'wb').write(d)
print(f'idblock {old_len} -> {new_len} bytes')
PY
