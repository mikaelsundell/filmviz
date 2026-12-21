#!/bin/bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
project_root="$(cd "$script_dir/.." && pwd)"

# Keep vendor trees and generated build output outside the formatting scope.
source_directories=(
    "$project_root/sources"
    "$project_root/ofx"
    "$project_root/python"
    "$project_root/examples"
    "$project_root/tests"
)

case "${1:-}" in
    "") action=format ;;
    --list) action=list ;;
    *) echo "Usage: $0 [--list]" >&2; exit 2 ;;
esac

if [ "$#" -gt 1 ]; then
    echo "Usage: $0 [--list]" >&2
    exit 2
fi

file_patterns=(
    -name '*.cpp' -o -name '*.cc' -o -name '*.cxx' -o -name '*.c'
    -o -name '*.h' -o -name '*.hpp' -o -name '*.hh' -o -name '*.hxx'
    -o -name '*.mm' -o -name '*.m' -o -name '*.metal' -o -name '*.cl'
)

if [ "$action" = list ]; then
    find "${source_directories[@]}" -type f \( "${file_patterns[@]}" \) -print
    exit 0
fi

formatter="${CLANG_FORMAT:-clang-format}"
if ! command -v "$formatter" >/dev/null 2>&1; then
    echo "clang-format is required; set CLANG_FORMAT to override its executable." >&2
    exit 1
fi

echo "Running clang-format across first-party source directories."
find "${source_directories[@]}" -type f \( "${file_patterns[@]}" \) -exec "$formatter" -i {} +
echo "Clang-format completed."
