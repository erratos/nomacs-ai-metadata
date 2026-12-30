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
. scripts/find-nomacs.sh
if [ ! -f build/libaiMetadataPlugin.so ]; then
    echo "Nothing to install: run scripts/build.sh first" >&2
    exit 1
fi
nomacs=$(find_nomacs) || {
    echo "nomacs not found: install it, or set NOMACS to its path" >&2
    exit 1
}
install -D -m 755 build/libaiMetadataPlugin.so "$dir/libaiMetadataPlugin.so"
install -D -m 755 build/generic/libaiMetadataStarter.so "$dir/generic/libaiMetadataStarter.so"
mkdir -p "$(dirname "$launcher")"
sed "s|@NOMACS@|$nomacs|" scripts/nomacs.in >"$launcher.new"
chmod 755 "$launcher.new"
mv "$launcher.new" "$launcher"
echo "Installed: $dir, $launcher"
case $(command -v nomacs) in
"$launcher") ;;
*) echo "Warning: $(dirname "$launcher") must come first in PATH for the panel to be there from the start" >&2 ;;
esac
