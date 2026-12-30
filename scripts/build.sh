#!/bin/sh
# Builds the plugin into build/ for the installed nomacs. Usage: scripts/build.sh [REVISION]
# nomacs does not install its headers: they are taken from its sources, at the same revision.
#
# Environment: NOMACS       the nomacs program, if it is not in PATH
#              NOMACS_REPO  another repository, for a fork
set -eu
cd "$(dirname "$0")/.."
. scripts/find-nomacs.sh
repo=${NOMACS_REPO:-https://github.com/nomacs/nomacs.git}
src=build/nomacs-src

nomacs=$(find_nomacs) || {
    echo "nomacs not found: install it, or set NOMACS to its path" >&2
    exit 1
}
# Many distributions only ship libnomacsCore.so.3, which CMake would not find by itself
library=$(ldd "$nomacs" 2>/dev/null | sed -n 's/.*libnomacsCore[^ ]* => \([^ ]*\).*/\1/p')

rev=${1:-}
fallback=
if [ -z "$rev" ]; then
    # "--about" (3.21.1 and later) gives the commit, which also suits development versions;
    # packages built without git only know the version, which is the name of the tag.
    version=$(QT_QPA_PLATFORM=offscreen "$nomacs" --version 2>/dev/null | sed -n 's/^Image Lounge \([0-9][0-9.]*\).*/\1/p' | head -n 1)
    commit=
    case $(QT_QPA_PLATFORM=offscreen "$nomacs" --help 2>/dev/null || true) in
    *--about*)
        commit=$(QT_QPA_PLATFORM=offscreen "$nomacs" --about 2>/dev/null |
            sed -n '2s/^\([0-9a-f]\{7,40\}\)\([^0-9a-f].*\)\{0,1\}$/\1/p')
        ;;
    esac
    rev=${commit:-$version}
    fallback=$version
    echo "Installed: $nomacs, version ${version:-unknown}${commit:+, commit $commit}"
fi
if [ -z "$rev" ]; then
    echo "Version of nomacs unknown: give it, for instance scripts/build.sh 3.23.5" >&2
    exit 1
fi

# Without the contents of the files, only fetched for the revision used
if [ ! -d "$src/.git" ]; then
    GIT_LFS_SKIP_SMUDGE=1 git clone --quiet --filter=blob:none --no-checkout "$repo" "$src"
    git -C "$src" sparse-checkout set ImageLounge/src
fi
known() { git -C "$src" rev-parse --quiet --verify "$1^{commit}" >/dev/null; }
known "$rev" || git -C "$src" fetch --quiet --tags "$repo"
if ! known "$rev"; then
    if [ -z "$fallback" ] || ! known "$fallback"; then
        echo "Revision $rev not found in $repo" >&2
        exit 1
    fi
    echo "Commit $rev not found in $repo: using version $fallback"
    rev=$fallback
fi
GIT_LFS_SKIP_SMUDGE=1 git -C "$src" checkout --quiet "$rev"
echo "Headers: nomacs $(git -C "$src" describe --tags --always)"

cmake -S . -B build -DNOMACS_SOURCE_DIR="$PWD/$src" ${library:+-DNOMACS_CORE_LIBRARY="$library"}
cmake --build build --parallel
ctest --test-dir build --output-on-failure
echo "Built: build/libaiMetadataPlugin.so. Next: scripts/install.sh"
# The title of its Plugins menu is only in nomacs when it was built with plugin support
if [ -n "$library" ] && ! grep -aq 'Pl&ugins' "$library"; then
    echo "Warning: this nomacs seems to be built without plugin support (as in Debian 13): it will not load this one" >&2
fi
