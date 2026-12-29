#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
set -eu

build_dir="${1:-build}"
project_root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
resources="${FILMVIZ_RESOURCES:-$project_root/resources}"
output="${2:-$build_dir/ofx/prebaked}"
lut_size="${FILMVIZ_OFX_PREBAKE_LUT_SIZE:-33}"

pregenerator=""
for directory in bin ofx/Release ofx/RelWithDebInfo ofx/MinSizeRel ofx/Debug; do
    candidate="$build_dir/$directory/filmviz_ofx_pregenerate"
    if [ -x "$candidate" ]; then
        pregenerator="$candidate"
        break
    fi
done

if [ -z "$pregenerator" ]; then
    echo "Filmviz OFX pregenerator is not built in $build_dir" >&2
    exit 1
fi

exec "$pregenerator" \
    --resources "$resources" \
    --output "$output" \
    --lut-size "$lut_size"
