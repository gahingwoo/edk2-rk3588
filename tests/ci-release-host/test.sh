#!/usr/bin/env bash
#
# .github/scripts/ci-release.sh against a "gh" that keeps the release in a
# folder: the first build, a newer one, an older one that comes late, a
# refused upload, and what --dry-run changes (nothing).
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
set -euo pipefail
script="$(cd "$(dirname "$0")/../.." && pwd)/.github/scripts/ci-release.sh"
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
mkdir -p "$t/bin"
cat >"$t/bin/gh" <<'GH'
#!/usr/bin/env bash
# release view|create|upload|edit|delete-asset, api: enough for the script.
R=$FAKE/release
echo "$*" >>"$FAKE/log"
title() { while [ $# -gt 0 ]; do [ "$1" != --title ] || echo "$2" >"$FAKE/title"; shift; done; }
case "$1 $2" in
"release view") [ -d "$R" ] || exit 1; case "$*" in *assets*) ls "$R" ;; *) cat "$FAKE/title" ;; esac ;;
"release create") case "$*" in *--target*) [ -z "${REFUSE_TARGET:-}" ] || exit 1 ;; esac
    mkdir "$R"; for a in "$@"; do case "$a" in "$DIR"/*) cp "$a" "$R" ;; esac; done; title "$@" ;;
"release upload") [ -z "${REFUSE_UPLOAD:-}" ] || exit 1; for a in "$@"; do case "$a" in "$DIR"/*) cp "$a" "$R" ;; esac; done ;;
"release edit") title "$@" ;;
"release delete-asset") rm "$R/$4" ;;
"api "*) case "$*" in *compare/bbbbbbb...a*) echo behind ;; *compare*) echo ahead ;; *PATCH*) exit 1 ;; esac ;;
*) echo "gh: $*" >&2; exit 1 ;;
esac
GH
chmod +x "$t/bin/gh"
export PATH="$t/bin:$PATH" FAKE="$t" GITHUB_REPOSITORY=o/r DIR="$t/files"

build() {   # letter, board...: the folder of a build
    export GITHUB_SHA="$(printf "%040d" 0 | tr 0 "$1")"
    shift
    rm -rf "$DIR"; mkdir "$DIR"
    for b in "$@"; do echo "$b $GITHUB_SHA" >"$DIR/${b}_UEFI_CI_${GITHUB_SHA::7}.img"; done
    echo '{}' >"$DIR/FEATURES.json"
    (cd "$DIR" && sha256sum ./*.img FEATURES.json >SHA256SUMS.txt)
    echo '| table |' >"$t/notes.md"
}
same() { diff <(ls "$DIR") <(ls "$t/release") && (cd "$t/release" && sha256sum --quiet -c SHA256SUMS.txt); }
go() { "$script" "$@" "$DIR" "$t/notes.md" >"$t/out"; }

build a rock-5b tspi-4m
go --dry-run; [ ! -d "$t/release" ]                         # nothing made
grep -q 'would run: gh release create ci' "$t/out"
REFUSE_TARGET=1 go; same                                    # the first one, also without --target
grep -q -- '--prerelease --latest=false' "$t/log"
build b rock-5b edge2
go --dry-run; [ -e "$t/release/tspi-4m_UEFI_CI_aaaaaaa.img" ]
grep -q 'would run: gh release delete-asset ci tspi-4m_UEFI_CI_aaaaaaa.img' "$t/out"
if REFUSE_UPLOAD=1 go; then exit 1; fi
[ -e "$t/release/tspi-4m_UEFI_CI_aaaaaaa.img" ]             # the old files are still there
go; same                                                    # replaced
build a rock-5b
go; [ -e "$t/release/edge2_UEFI_CI_bbbbbbb.img" ]           # an older build comes late
grep -q 'not replaced' "$t/out"
build c tspi-4m
cp "$DIR/tspi-4m_UEFI_CI_ccccccc.img" "$DIR/tspi-4m_UEFI_Release_ccccccc.img"
if go 2>/dev/null; then exit 1; fi                          # a name the tools take for a release
echo ok
