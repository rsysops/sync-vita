#!/usr/bin/env bash
# Builds a release of VitaSync and gathers its files in dist/v<VERSION>/:
# the plugin and the VitaSync Cast app (both built with RELEASE=1, so they
# carry the plain VERSION, no "-dev"), vitactl.py stamped with the same
# version, vitamap.py, wayland_grab.py, the udev rule, the controls map example, the
# vita-testing skill, the licences and SHA256SUMS. It checks that every part says the same
# version. It publishes nothing: it prints the gh command to run.
#
# ./release.sh            from a clean tree, VERSION not yet tagged
set -euo pipefail

cd "$(dirname "$0")"

die() { echo "release: $*" >&2; exit 1; }

VERSION=$(RELEASE=1 ./version.sh)
TAG="v$VERSION"
APP_VER=$(printf '%02d.%02d' "$(cut -d. -f1 <<<"$VERSION")" "$(cut -d. -f2 <<<"$VERSION")")
OUT="dist/$TAG"

[[ -z $(git status --porcelain) ]] || die "the tree has changes: commit them first"
if git rev-parse -q --verify "refs/tags/$TAG" >/dev/null ||
   git ls-remote --exit-code --tags origin "refs/tags/$TAG" >/dev/null 2>&1; then
    die "$TAG already exists: raise VERSION first"
fi
COMMIT=$(git rev-parse HEAD)

echo "== VitaSync $VERSION from $(git rev-parse --short HEAD)"
RELEASE=1 ./build-vita.sh
RELEASE=1 ./build-cast.sh

# Every part must carry the release's version.
# Whole strings: "1.0" alone could match anything, and "-dev" or a test
# flavour ("+timing") must not pass. No grep -q: under pipefail, strings
# would fail once grep stops reading.
carries() { strings -a "$1" | grep -xF -- "$2" >/dev/null; }
carries src/VitaSync/VitaSync.elf "VitaSync plugin $VERSION" ||
    die "the plugin isn't a $VERSION release build"
carries src/VitaCast/build/VitaSyncCast.velf "VitaSync Cast $VERSION" ||
    die "the app isn't a $VERSION release build"
unzip -p src/VitaCast/build/VitaSyncCast.vpk sce_sys/param.sfo | grep -qaF "$APP_VER" ||
    die "the app's param.sfo lacks APP_VER $APP_VER"

rm -rf "$OUT"
mkdir -p "$OUT"
cp src/VitaSync/VitaSync.skprx src/VitaCast/build/VitaSyncCast.vpk \
   src/linux/vitamap.py src/linux/wayland_grab.py src/linux/70-vitasync.rules \
   src/linux/cast-map.example.conf LICENSE THIRD-PARTY.md "$OUT/"
sed 's/^VERSION = "dev"$/VERSION = "'"$VERSION"'"/' src/linux/vitactl.py > "$OUT/vitactl.py"
chmod +x "$OUT/vitactl.py"
grep -qx "VERSION = \"$VERSION\"" "$OUT/vitactl.py" || die "couldn't stamp vitactl.py"
python3 -I -c 'import ast, sys; ast.parse(open(sys.argv[1]).read())' "$OUT/vitactl.py"
(cd .claude/skills && zip -qrX "../../$OUT/vita-testing-skill.zip" vita-testing)
(cd "$OUT" && sha256sum -- * > SHA256SUMS)

echo
echo "== $OUT:"
ls -l "$OUT"
echo
echo "Write the release notes, then publish with:"
echo "  gh release create $TAG $OUT/* --target $COMMIT --title \"VitaSync $VERSION\" --notes-file NOTES.md"
