#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
# Prepare a checksum-verified OFX handoff from a completed local build.
set -euo pipefail

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_dir=$(cd "$script_dir/../.." && pwd)

if [[ ${1:-} == --help || ${1:-} == -h ]]; then
    printf 'Usage: %s [path/to/Filmviz.ofx.bundle]\n' "${0##*/}"
    printf 'Defaults to build.release/ofx/Filmviz.ofx.bundle. Writes a new handoff under working/.\n'
    exit 0
fi
if (( $# > 1 )); then
    printf 'error: expected one optional OFX bundle path\n' >&2
    exit 1
fi

source_bundle=${1:-"$repo_dir/build.release/ofx/Filmviz.ofx.bundle"}
source_bundle=${source_bundle%/}
if [[ ${source_bundle##*/} != Filmviz.ofx.bundle || ! -f $source_bundle/Contents/MacOS/Filmviz.ofx ]]; then
    printf 'error: expected a Filmviz.ofx.bundle with an OFX binary at %s\n' "$source_bundle" >&2
    exit 1
fi
source_bundle=$(cd -- "$source_bundle" && pwd -P)
codesign --verify --deep --strict "$source_bundle"

# Publish the handoff for the other local account only after it passes verification.
umask 022
mkdir -p "$repo_dir/working"
handoff=$(mktemp -d "$repo_dir/working/ofx-macos.XXXXXXXX")
trap 'rm -rf "$handoff"' EXIT
(
    cd "$handoff"
    ditto -c -k --keepParent "$source_bundle" Filmviz.ofx.bundle.zip
    unzip -tq Filmviz.ofx.bundle.zip >/dev/null
    shasum -a 256 Filmviz.ofx.bundle.zip > SHA256SUMS
)
chmod 0644 "$handoff/Filmviz.ofx.bundle.zip" "$handoff/SHA256SUMS"
chmod 0755 "$handoff"
trap - EXIT
printf 'Handoff: %s\n' "${handoff#"$repo_dir/"}"
