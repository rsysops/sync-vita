#!/usr/bin/env bash
# Prints the version string builds stamp: the VERSION file's version, with
# "-dev" unless RELEASE=1 (release.sh). With --build, the plugin's build
# number instead: MAJOR*100 + MINOR*10 + PATCH (2.0.0 -> 200), so MINOR and
# PATCH stay single digits. Used by build-vita.sh and build-cast.sh.
set -euo pipefail

cd "$(dirname "$0")"

version=$(tr -d ' \t\r\n' < VERSION)
if ! [[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "error: VERSION must be MAJOR.MINOR.PATCH, not '$version'" >&2
    exit 1
fi
if ! [[ $version =~ ^[0-9]+\.[0-9]\.[0-9]$ ]]; then
    echo "error: VERSION '$version': MINOR and PATCH must be 0-9 (the build number is" \
         "MAJOR*100 + MINOR*10 + PATCH)" >&2
    exit 1
fi
if [[ ${1:-} == --build ]]; then
    IFS=. read -r major minor patch <<<"$version"
    echo $((major * 100 + minor * 10 + patch))
elif [[ ${RELEASE:-0} == 1 ]]; then
    echo "$version"
else
    echo "$version-dev"
fi
