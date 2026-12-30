#!/bin/sh
# Copies the built plugin into the home folder: no root access needed. "--remove" undoes it.
set -eu
cd "$(dirname "$0")/.."
dir=${XDG_DATA_HOME:-$HOME/.local/share}/nomacs-ai-metadata
launcher=$HOME/.local/bin/nomacs
if [ -e "$launcher" ] && ! grep -q nomacs-ai-metadata "$launcher"; then
    echo "$launcher exists and is not ours: nothing done" >&2
    exit 1
fi
if [ "${1:-}" = --remove ]; then
    rm -f "$launcher" "$dir/libaiMetadataPlugin.so" "$dir/generic/libaiMetadataStarter.so"
    if [ -d "$dir" ]; then rmdir "$dir/generic" "$dir"; fi
    echo "Removed"
    exit
fi
install -D -m 755 build/libaiMetadataPlugin.so "$dir/libaiMetadataPlugin.so"
install -D -m 755 build/generic/libaiMetadataStarter.so "$dir/generic/libaiMetadataStarter.so"
install -D -m 755 scripts/nomacs "$launcher"
echo "Installed: $dir, $launcher"
