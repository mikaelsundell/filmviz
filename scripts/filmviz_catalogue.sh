#!/usr/bin/env bash
# Generate downloadable packs; no upload or local Adobe/Resolve installation.
set -euo pipefail
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
exec "${FILMVIZ_PYTHON:-${PYTHON:-python3}}" -B "$SCRIPT_DIR/../tools/catalogue/generate_catalogue.py" "$@"
