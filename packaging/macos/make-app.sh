#!/bin/bash
# Makes the Mac installer: a self-contained Penwright.app (Qt, Poppler, the Breeze icons and
# a whole LibreOffice inside it) on a .dmg disk image with a shortcut to Applications.
#
#   packaging/macos/make-app.sh BUILD_DIR LIBREOFFICE_APP BREEZE_ICONS_SRC OUTPUT_DMG [EXTRA_LIB_DIR]
#
# BUILD_DIR holds the built Penwright.app, LIBREOFFICE_APP is an installed LibreOffice.app,
# BREEZE_ICONS_SRC a checkout of KDE's breeze-icons, EXTRA_LIB_DIR where our own Poppler
# build lives (for macdeployqt). The app is signed "ad hoc" (no Apple Developer account),
# so the first launch needs the steps in "How to open Penwright.txt".
set -euo pipefail

build=$1
lo_app=$2
breeze=$3
dmg=$4
extra_libs=${5:-}
src=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
app="$work/Penwright.app"

echo "== Copy the app"
ditto "$build/Penwright.app" "$app"
res="$app/Contents/Resources"
mkdir -p "$res/penwright/hunspell" "$res/penwright/wordlists" "$res/icons"

echo "== Dictionary and word lists"
cp "$src"/data/hunspell/en_US-large.aff "$src"/data/hunspell/en_US-large.dic "$src"/data/hunspell/README_en_US-large.txt \
   "$res/penwright/hunspell/"
cp "$src"/data/wordlists/biblical-en.txt "$res/penwright/wordlists/"

echo "== App icon"
iconset="$work/penwright.iconset"
mkdir -p "$iconset"
for size in 16 32 128 256 512; do
    rsvg-convert -w $size -h $size "$src/data/icons/penwright.svg" -o "$iconset/icon_${size}x${size}.png"
    rsvg-convert -w $((size * 2)) -h $((size * 2)) "$src/data/icons/penwright.svg" -o "$iconset/icon_${size}x${size}@2x.png"
done
iconutil -c icns "$iconset" -o "$res/penwright.icns"
rm -rf "$iconset"

echo "== Breeze icons (light and dark)"
# The source tree keeps the light set in icons/ and the dark one in icons-dark/.
test -f "$breeze/icons/index.theme"
ditto "$breeze/icons" "$res/icons/breeze"
if [ -d "$breeze/icons-dark" ]; then
    ditto "$breeze/icons-dark" "$res/icons/breeze-dark"
fi
# Drop links that point nowhere (the build normally generates some sizes); codesign rejects them.
find "$res/icons" -type l ! -exec test -e {} \; -delete

echo "== Qt and other libraries (macdeployqt)"
deploy_args=(-verbose=1 -always-overwrite -codesign=-)
if [ -n "$extra_libs" ]; then
    deploy_args+=("-libpath=$extra_libs")
fi
macdeployqt "$app" "${deploy_args[@]}"

echo "== LibreOffice"
# Copied after macdeployqt so it leaves LibreOffice's own libraries alone. Penwright finds
# it at Contents/Resources/LibreOffice.app/Contents/Frameworks (see LokEngine::programDir).
ditto "$lo_app" "$res/LibreOffice.app"

echo "== Sign ad hoc"
# Apple silicon refuses to run code with no signature at all; an ad hoc one is enough for an
# app the user opens themselves. LibreOffice keeps its own signature.
codesign --force --sign - --timestamp=none "$app" || codesign --force --deep --sign - --timestamp=none "$app"
codesign --verify --verbose=2 "$app" || echo "warning: codesign --verify complained (see above)"

echo "== Disk image"
stage="$work/dmg"
mkdir -p "$stage"
mv "$app" "$stage/"
ln -s /Applications "$stage/Applications"
cp "$src/packaging/macos/How to open Penwright.txt" "$stage/"
rm -f "$dmg"
hdiutil create -volname "Penwright" -srcfolder "$stage" -fs HFS+ -format ULMO -ov "$dmg"
ls -lh "$dmg"
rm -rf "$work"
