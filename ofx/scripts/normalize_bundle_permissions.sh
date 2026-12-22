#!/bin/sh
# Runtime resources must remain readable after an administrator installs the bundle.
set -eu
if [ "$#" -ne 1 ] || [ ! -f "$1/Contents/MacOS/Filmviz.ofx" ]; then
    echo "Usage: $0 <Filmviz.ofx.bundle>" >&2
    exit 1
fi
# Add read/traverse permission without removing existing executable bits or
# granting write access to another user. Source data may have mode 0600.
chmod -R a+rX "$1"
