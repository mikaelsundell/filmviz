#!/usr/bin/env bash
# Build a local family gallery from installed FVPROF packages; no publishing.
set -euo pipefail
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec "${FILMVIZ_PYTHON:-${PYTHON:-python3}}" -B "$script_dir/../tools/profile_import/review_stock_families.py" "$@"
