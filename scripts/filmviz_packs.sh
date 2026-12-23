#!/usr/bin/env bash
# Generate packs and upload-ready downloads; never publish them.
set -euo pipefail
script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
exec "${FILMVIZ_PYTHON:-${PYTHON:-python3}}" -B "$script_dir/../tools/catalogue/generate_packs.py" "$@"
