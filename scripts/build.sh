#!/bin/sh
# Builds the plugin into build/. Usage: scripts/build.sh [NOMACS_REPOSITORY [REVISION]]
# nomacs does not install its headers, so its sources are cloned into build/nomacs-src.
set -eu
cd "$(dirname "$0")/.."
repo=${1:-https://github.com/nomacs/nomacs.git}
rev=${2:-}
if [ -z "$rev" ] && command -v pacman >/dev/null; then
    # 3.23.5.r86.g20c3717e-1 -> 20c3717e (nomacs-git), 3.22.0-1 -> 3.22.0 (nomacs)
    version=$(pacman -Q nomacs | cut -d' ' -f2)
    version=${version%-*}
    case $version in
    *.g*) rev=${version##*.g} ;;
    *) rev=$version ;;
    esac
fi
if [ -z "$rev" ]; then
    echo "Give the revision of the installed nomacs: scripts/build.sh REPOSITORY REVISION" >&2
    exit 1
fi
if [ ! -d build/nomacs-src ]; then
    GIT_LFS_SKIP_SMUDGE=1 git clone "$repo" build/nomacs-src
fi
git -C build/nomacs-src cat-file -e "$rev^{commit}" 2>/dev/null || git -C build/nomacs-src fetch --tags "$repo"
git -C build/nomacs-src checkout -q "$rev"
cmake -S . -B build -DNOMACS_SOURCE_DIR="$PWD/build/nomacs-src"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
echo "Built: build/libaiMetadataPlugin.so"
