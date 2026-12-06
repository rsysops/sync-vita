#!/usr/bin/env bash
# Builds the VitaSync Cast app (src/VitaCast) on Linux with the same vitasdk
# Docker image as the plugin. Writes src/VitaCast/build/VitaSyncCast.vpk
# (install it with VitaShell) and build/eboot.bin (to replace an installed
# copy's ux0:app/VSCT00001/eboot.bin).
set -euo pipefail

cd "$(dirname "$0")"

IMAGE="vitasdk/vitasdk:2026.08"

docker run --rm \
    -v "$PWD/src/VitaCast:/src" \
    -w /src \
    --user "$(id -u):0" \
    "$IMAGE" \
    bash -c '
        set -e
        rm -rf build
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
        make -C build
    '

echo "Build complete: src/VitaCast/build/VitaSyncCast.vpk"
