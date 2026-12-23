#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
# Optional: export FILMVIZ_CMAKE_GENERATOR=Xcode (or pass --generator).
set -euo pipefail
script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
exec "${FILMVIZ_PYTHON:-python3}" "$script_dir/tools/development/workflow.py" build "$@"
