#!/usr/bin/env bash
#
# Put the images of a build of master on the rolling pre-release "ci", without
# ever leaving the repository without one.
#
#   ci-release.sh [--dry-run] <folder with the files> <notes.md>
#
# The folder and the notes come from misc/features.py release. The names of
# the images carry the commit, so the new ones are uploaded beside the old
# ones, and only then the old ones go. A failure on the way leaves a release
# with usable files. A build that is older than the published one changes
# nothing. --dry-run asks GitHub, and prints what it would change.
#
# "tspi-4m_UEFI_Release_" may not be in a name here: Maskrom Studio takes the
# newest release with such a file, pre-release or not, and would write a test
# build for everybody.
#
# Needs GH_TOKEN with contents: write, GITHUB_REPOSITORY and GITHUB_SHA.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
set -euo pipefail

change() { "$@"; }
if [ "${1:-}" = --dry-run ]; then
    shift
    change() { printf 'would run:'; printf ' %q' "$@"; echo; }
fi
dir=$1 table=$2
repo=$GITHUB_REPOSITORY sha=$GITHUB_SHA short=${GITHUB_SHA::7}

files=("$dir"/*)
[ -f "$dir/SHA256SUMS.txt" ] || { echo "no SHA256SUMS.txt in $dir" >&2; exit 1; }
ls "$dir"/*_UEFI_CI_"$short".img >/dev/null || { echo "no image of $short in $dir" >&2; exit 1; }
for f in "${files[@]}"; do
    case "$(basename "$f")" in
        *_UEFI_Release_* | *_UEFI_Debug_*) echo "$f has the name of a release" >&2; exit 1 ;;
    esac
done
(cd "$dir" && sha256sum --quiet -c SHA256SUMS.txt)

title="CI build $short $(date -u +%Y-%m-%d)"
notes=$(mktemp)
trap 'rm -f "$notes"' EXIT
{
    cat <<EOF
The newest build of master for every board, for testing. It is replaced with every change. Most users want a [release](https://github.com/$repo/releases/latest) instead.

These images have not been run on a board. Take the one for your board only, and make sure that you can write your old firmware back first. How to flash: [README](https://github.com/$repo#ready-images-for-windows).

EOF
    cat "$table"
    echo
    echo "What each image supports, for tools: \`FEATURES.json\`. Built from $sha."
} >"$notes"

if ! name=$(gh release view ci -R "$repo" --json name --jq .name 2>/dev/null); then
    # The token of a workflow may be refused to tag a commit that changes a
    # workflow; without --target GitHub picks the newest commit itself.
    change gh release create ci "${files[@]}" -R "$repo" --target "$sha" --prerelease --latest=false --title "$title" --notes-file "$notes" ||
        change gh release create ci "${files[@]}" -R "$repo" --prerelease --latest=false --title "$title" --notes-file "$notes"
    exit 0
fi

old=$(sed -nE 's/^CI build ([0-9a-f]{7,40}) .*/\1/p' <<<"$name")
if [ -n "$old" ] && [ "$(gh api "repos/$repo/compare/$old...$sha" --jq .status 2>/dev/null)" = behind ]; then
    echo "::notice::the ci release is from $old, which is newer than $short: not replaced"
    exit 0
fi

change gh release upload ci "${files[@]}" -R "$repo" --clobber
change gh api -X PATCH "repos/$repo/git/refs/tags/ci" -f sha="$sha" -F force=true --silent ||
    echo "::warning::the tag ci still points at the build before; the files are the new ones"
change gh release edit ci -R "$repo" --title "$title" --notes-file "$notes" --prerelease --latest=false

gh release view ci -R "$repo" --json assets --jq '.assets[].name' | while read -r a; do
    [ -e "$dir/$a" ] || change gh release delete-asset ci "$a" -R "$repo" --yes
done
