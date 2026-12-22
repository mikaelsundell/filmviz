#!/bin/sh
set -eu

log="${FILMVIZ_OFX_LOG_PATH:-$HOME/Library/Logs/Filmviz/filmviz_ofx.log}"

if [ ! -f "$log" ]; then
    echo "Filmviz OFX log does not exist yet:"
    echo "  $log"
    exit 1
fi

if [ "$(uname -s)" = "Darwin" ]; then
    open "$log"
else
    ${PAGER:-less} "$log"
fi
