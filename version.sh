#!/usr/bin/env bash
# Prints the version string builds stamp: the VERSION file's version, with
# "-dev" unless RELEASE=1 (release.sh). With --build, the plugin's build
# number instead: MAJOR*100 + MINOR (1.0 -> 100, 1.10 -> 110), so MINOR stays
# under 100. Used by build-vita.sh and build-cast.sh.
set -euo pipefail

cd "$(dirname "$0")"

version=$(tr -d ' \t\r\n' < VERSION)
if ! [[ $version =~ ^[1-9][0-9]*\.(0|[1-9][0-9]?)$ ]]; then
    echo "error: VERSION must be MAJOR.MINOR (MAJOR from 1, MINOR 0-99, no leading zero)," \
         "not '$version'" >&2
    exit 1
fi
if [[ ${1:-} == --build ]]; then
    IFS=. read -r major minor <<<"$version"
    echo $((major * 100 + minor))
elif [[ ${RELEASE:-0} == 1 ]]; then
    echo "$version"
else
    echo "$version-dev"
fi
