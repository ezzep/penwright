#!/usr/bin/env bash
# Builds Penwright for Windows and lays out everything the installer ships, in stage/.
# Runs in an MSYS2 UCRT64 shell (see .github/workflows/windows.yml):
#   packaging/windows/build.sh <libreoffice-program-dir> [stage-dir]
# The LibreOffice folder is copied in whole, so the installed Penwright needs nothing else.
set -euo pipefail

src=$(cd "$(dirname "$0")/../.." && pwd)
lo_program=$(cd "$1" && pwd)
stage=${2:-$src/stage}
build=$src/build-windows

rm -rf "$stage"
cmake -G Ninja -B "$build" -S "$src" -DCMAKE_BUILD_TYPE=Release -DWITH_KF6=OFF \
      -DBUILD_TESTING="${BUILD_TESTING:-ON}" -DPENWRIGHT_TEST_TIMEOUT=150 -DCMAKE_INSTALL_PREFIX="$stage"
cmake --build "$build"
cmake --install "$build" --strip

bin=$stage/bin
# Qt plugins next to the exe (Qt always looks there): the window system, styles, SVG
# icons and images, and network (for the local grammar server).
plugins=$(qtpaths6 --query QT_INSTALL_PLUGINS 2>/dev/null || echo /ucrt64/share/qt6/plugins)
for d in platforms styles imageformats iconengines tls networkinformation generic; do
    [ -d "$plugins/$d" ] && cp -r "$plugins/$d" "$bin/"
done
rm -f "$bin"/*/*d.dll.debug "$bin"/*/*.debug

# Every MinGW DLL that the exe and plugins need, found by walking the imports until no
# new ones turn up.
copy_deps() {
    local changed=1
    while [ $changed = 1 ]; do
        changed=0
        while read -r dll; do
            name=$(basename "$dll")
            if [ ! -f "$bin/$name" ]; then
                cp "$dll" "$bin/"
                changed=1
            fi
        done < <(find "$bin" -name '*.exe' -o -name '*.dll' | xargs -d '\n' ldd 2>/dev/null \
                 | awk '{print $3}' | grep -i '^/ucrt64/' | sort -u)
    done
}
copy_deps

# The Breeze icon theme (Windows has no icon themes of its own). MSYS2 may ship it as
# folders or as compiled resource files (breeze-icons.rcc); Penwright loads either.
mkdir -p "$stage/share/icons"
pacman -Ql mingw-w64-ucrt-x86_64-breeze-icons | grep -E 'index\.theme$|\.rcc$' || true
found_icons=0
while read -r rcc; do
    cp "$rcc" "$stage/share/icons/" && found_icons=1
done < <(pacman -Qlq mingw-w64-ucrt-x86_64-breeze-icons | grep -E '/breeze-icons(-dark)?\.rcc$' || true)
for theme in breeze breeze-dark; do
    index=$(pacman -Qlq mingw-w64-ucrt-x86_64-breeze-icons | grep -E "/icons/$theme/index\.theme$" | head -n 1 || true)
    if [ -n "$index" ] && [ "$found_icons" = 0 ]; then
        cp -rL "$(dirname "$index")" "$stage/share/icons/"
    fi
done
ls "$stage/share/icons"
[ -f "$stage/share/icons/breeze/index.theme" ] || [ -f "$stage/share/icons/breeze-icons.rcc" ] \
    || { echo "Breeze icons missing"; exit 1; }

# LibreOffice, the engine, as its own folder beside bin/.
cp -r "$(dirname "$lo_program")" "$stage/libreoffice"
[ -f "$stage/libreoffice/program/mergedlo.dll" ] || [ -f "$stage/libreoffice/program/sofficeapp.dll" ] \
    || { echo "LibreOffice copy has no mergedlo.dll"; exit 1; }
# Penwright uses LibreOffice in American English for word processing, so leave out the
# other languages' menus and dictionaries, extra icon themes and the help pages. (This
# is what installing LibreOffice without language packs gives you.)
lo=$stage/libreoffice
for d in "$lo"/share/extensions/*/; do
    case $(basename "$d") in dict-en) ;; *) rm -rf "$d" ;; esac
done
for d in "$lo"/program/resource/*/; do
    case $(basename "$d") in en_US|en-US|common) ;; *) rm -rf "$d" ;; esac
done
find "$lo/share/registry/res" -name '*.xcd' ! -name '*en-US*' ! -name '*en_US*' -delete 2>/dev/null || true
for z in "$lo"/share/config/images_*.zip; do
    case $(basename "$z") in images_colibre.zip|images_colibre_dark.zip) ;; *) rm -f "$z" ;; esac
done
rm -rf "$lo/help" "$lo/readmes"
ls "$lo/share/extensions" "$lo/share/registry/res" 2>/dev/null || true

# LibreOffice's own installer puts the Visual C++ runtime into Windows; carry it instead.
for dll in vcruntime140.dll vcruntime140_1.dll msvcp140.dll msvcp140_1.dll msvcp140_2.dll \
           msvcp140_atomic_wait.dll msvcp140_codecvt_ids.dll concrt140.dll; do
    sys=/c/Windows/System32/$dll
    if [ -f "$sys" ] && [ ! -f "$stage/libreoffice/program/$dll" ]; then
        cp "$sys" "$stage/libreoffice/program/"
    fi
done

cp "$src/LICENSE" "$stage/LICENSE.txt"
du -sh "$stage"
(cd "$stage" && du -h --max-depth=3 . | sort -h | tail -n 40)
(cd "$stage/libreoffice/program" && ls -S -l | head -n 25)
