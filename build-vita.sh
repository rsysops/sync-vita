#!/usr/bin/env bash
# Builds the Vita kernel plugin (VitaSync.skprx) on Linux with the vitasdk
# Docker image. Extra arguments go to make,
# e.g. ./build-vita.sh DEBUG=1 or ./build-vita.sh DISPLAY_OFF_OLED=1.
# The plugin gets the VERSION file's version, with "-dev" unless RELEASE=1
# (release.sh), and its build number (version.sh --build).
set -euo pipefail

cd "$(dirname "$0")"

VERSION=$(./version.sh)
BUILD=$(./version.sh --build)

IMAGE="vitasdk/vitasdk:2026.08"

docker run --rm \
    -v "$PWD/src/VitaSync:/src" \
    -w /src \
    --user "$(id -u):0" \
    "$IMAGE" \
    bash -c '
        set -e
        make clean "$@"
        make "$@"
        # A kernel plugin must import only kernel libraries; a user-mode
        # SceLibKernel import builds fine but the plugin fails on the Vita.
        if arm-vita-eabi-objdump -h VitaSync.elf | grep -q "fstubs\.SceLibKernel"; then
            echo "error: VitaSync.elf imports the user-mode SceLibKernel" >&2
            exit 1
        fi
    ' make VERSION="$VERSION" BUILD="$BUILD" "$@"

echo "Build complete: src/VitaSync/VitaSync.skprx (version $VERSION, build $BUILD)"
