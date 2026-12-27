#!/usr/bin/env bash
# Builds the VitaSync Cast app (src/VitaCast) on Linux with the same vitasdk
# Docker image as the plugin. Writes src/VitaCast/build/VitaSyncCast.vpk
# (install it with VitaShell) and build/eboot.bin (to replace an installed
# copy's ux0:app/VSCT00001/eboot.bin). The app gets the VERSION file's
# version, with "-dev" unless RELEASE=1 (release.sh).
#
#   ./build-cast.sh LOG=1      test only: the app keeps a log in
#                              ux0:data/VitaSyncCast/log.txt (src/log.h);
#                              the two builds below do too
#   ./build-cast.sh TIMING=1   test only: logs where each picture's time goes
#                              (src/VitaCast/src/timing.h), and answers
#                              testing/loop_latency.py
#   ./build-cast.sh NETPROBE=1 test only: no cast; measures the Wi-Fi with
#                              testing/wifi_probe.py (src/netprobe.c)
set -euo pipefail

cd "$(dirname "$0")"

LOG=0
TIMING=0
NETPROBE=0
for arg in "$@"; do
    case "$arg" in
        LOG=0 | LOG=1) LOG=${arg#LOG=} ;;
        TIMING=0 | TIMING=1) TIMING=${arg#TIMING=} ;;
        NETPROBE=0 | NETPROBE=1) NETPROBE=${arg#NETPROBE=} ;;
        *) echo "usage: $0 [LOG=1] [TIMING=1] [NETPROBE=1]" >&2; exit 2 ;;
    esac
done

VERSION=$(./version.sh)

IMAGE="vitasdk/vitasdk:2026.08"

docker run --rm \
    -v "$PWD/src:/src" \
    -e VERSION="$VERSION" \
    -e LOG="$LOG" \
    -e TIMING="$TIMING" \
    -e NETPROBE="$NETPROBE" \
    -w /src/VitaCast \
    --user "$(id -u):0" \
    "$IMAGE" \
    bash -c '
        set -e
        rm -rf build
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DVSC_VERSION="$VERSION" -DLOG="$LOG" -DTIMING="$TIMING" -DNETPROBE="$NETPROBE" >/dev/null
        make -C build
    '

echo "Build complete: src/VitaCast/build/VitaSyncCast.vpk (version $VERSION)"
