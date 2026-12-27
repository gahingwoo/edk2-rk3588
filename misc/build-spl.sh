#!/usr/bin/env bash
#
# Build the TaishanPi 4M SPL from source: the commit misc/tspi-4m-idbloader.img
# was built from, plus misc/uboot-patches, behind the DDR init blob taken from
# that file.  Output: misc/build/tspi-4m-idbloader.img, which
# configs/tspi-4m.conf prefers when it exists.
#
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
set -euo pipefail

MISC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UBOOT_URL="${UBOOT_URL:-https://github.com/gahingwoo/u-boot.git}"
UBOOT_COMMIT=724b90236f0890bfca8b1e9a4b0c3d9617ce59f8
OLD="$MISC/tspi-4m-idbloader.img"
OUT="$MISC/build"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"

git init -q "$WORK/src"
git -C "$WORK/src" fetch -q --depth 1 "$UBOOT_URL" "$UBOOT_COMMIT"
git -C "$WORK/src" -c advice.detachedHead=false checkout -q FETCH_HEAD
for p in "$MISC"/uboot-patches/*.patch; do
    patch -p1 -d "$WORK/src" --forward --batch -s < "$p"
    echo " => applied ${p##*/}"
done

# RKNS: a table of stages at 0x78, 0x58 bytes each: first sector, sectors.
python3 - "$OLD" "$WORK/ddr.bin" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
assert d[:4] == b'RKNS'
first, count = struct.unpack_from('<HH', d, 0x78)
spl, spl_count = struct.unpack_from('<HH', d, 0x78 + 0x58)
open(sys.argv[2], 'wb').write(d[first * 512:(first + count) * 512])
print(f' => DDR init blob: {count * 512} bytes; the SPL there now: {spl_count * 512} bytes')
PY

MAKE=(make -C "$WORK/src" O="$WORK/build")
[ "$(uname -m)" = aarch64 ] || MAKE+=(CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}")
"${MAKE[@]}" -s lckfb-tspi-4m-rk3588_defconfig
"$WORK/src/scripts/kconfig/merge_config.sh" -m -O "$WORK/build" "$WORK/build/.config" "$MISC/uboot-patches/tspi-4m.config" > /dev/null
"${MAKE[@]}" -s olddefconfig
grep '^CONFIG' "$MISC/uboot-patches/tspi-4m.config" | while IFS= read -r line; do
    grep -qxF -- "$line" "$WORK/build/.config" || { echo "'$line' did not take" >&2; exit 1; }
done
"${MAKE[@]}" -s -j"$(nproc)" spl/u-boot-spl.bin tools > "$WORK/log" 2>&1 || { tail -40 "$WORK/log"; exit 1; }

SPL="$WORK/build/spl/u-boot-spl.bin"
echo " => u-boot-spl.bin: $(stat -c%s "$SPL") bytes, $(grep '^CONFIG_SPL_MAX_SIZE' "$WORK/build/.config")"
for tag in ArmbianOnce/1 ArmbianCommand/1 RecoveryKey/1; do
    grep -qa "$tag" "$SPL" || { echo "no $tag in the SPL" >&2; exit 1; }
done
for sym in rockchip_spl_dnl_key longjmp; do
    grep -qw "$sym" "$WORK/build/spl/u-boot-spl.sym" || { echo "$sym is not in the SPL" >&2; exit 1; }
done
# Nothing of the SPL in use may be missing: its device tree has to be the
# same, and every text of it has to be there.
python3 - "$OLD" "$SPL" <<'PY'
import re, struct, sys
d = open(sys.argv[1], 'rb').read()
first, count = struct.unpack_from('<HH', d, 0x78 + 0x58)
old, new = d[first * 512:(first + count) * 512], open(sys.argv[2], 'rb').read()
def split(x):
    i = x.rfind(b'\xd0\x0d\xfe\xed')
    return x[:i], x[i:i + struct.unpack('>I', x[i + 4:i + 8])[0]]
(old, old_dtb), (new, new_dtb) = split(old), split(new)
assert old_dtb == new_dtb, 'the device tree in the SPL is another one'
text = lambda x: set(t for t in re.findall(rb'[ -~]{12,}', x) if len(re.findall(rb'[A-Za-z]{3,}', t)) > 1 and b'U-Boot SPL 20' not in t)
missing = sorted(t for t in text(old) if t not in new)
assert not missing, f'the SPL in use has more: {missing}'
print(' => the same device tree and all texts of the SPL in use')
PY
"$WORK/build/tools/mkimage" -n rk3588 -T rksd -d "$WORK/ddr.bin:$SPL" "$OUT/tspi-4m-idbloader.img" > /dev/null
[ "$(head -c 4 "$OUT/tspi-4m-idbloader.img")" = RKNS ]
# Up to the Armbian request at sector 2047.
[ "$(stat -c%s "$OUT/tspi-4m-idbloader.img")" -le $(((2047 - 64) * 512)) ]
echo " => $OUT/tspi-4m-idbloader.img ($(stat -c%s "$OUT/tspi-4m-idbloader.img") bytes)"
