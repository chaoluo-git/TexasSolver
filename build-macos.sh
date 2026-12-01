#!/bin/bash
# Build a self-contained TexasSolverGui.app and .dmg on macOS.
#
# Requirements (Homebrew): brew install qt@5 libomp
# Optional env vars:
#   QT_DIR         Qt 5 prefix (default: $(brew --prefix qt@5))
#   LIBOMP_PREFIX  libomp prefix (auto-detected by TexasSolverGui.pro)
#   BUILD_DIR      build directory (default: <repo>/build-mac)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build-mac}"
QT_DIR="${QT_DIR:-$(brew --prefix qt@5 2>/dev/null || true)}"
APP_NAME=TexasSolverGui

if [ -z "$QT_DIR" ] || [ ! -x "$QT_DIR/bin/qmake" ]; then
    echo "Qt 5 not found. Install it with 'brew install qt@5' or set QT_DIR." >&2
    exit 1
fi
BREW_PREFIX="$(brew --prefix 2>/dev/null || echo /usr/local)"

mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"

"$QT_DIR/bin/qmake" "$REPO_ROOT/TexasSolverGui.pro" CONFIG+=release CONFIG+=sdk_no_version_check
make -j"$(sysctl -n hw.ncpu)"

APP="$BUILD_DIR/$APP_NAME.app"
FW="$APP/Contents/Frameworks"
"$QT_DIR/bin/macdeployqt" "$APP"

# macdeployqt does not resolve @rpath dependencies of bundled Homebrew dylibs
# (e.g. libbrotlidec -> @rpath/libbrotlicommon), so copy any missing ones and
# rewrite remaining absolute Homebrew references to point inside the bundle.
fix_deps() {
    local changed=1
    while [ "$changed" -eq 1 ]; do
        changed=0
        while IFS= read -r bin; do
            local self_id
            self_id="$(otool -D "$bin" | tail -n +2)"
            while IFS= read -r dep; do
                [ "$dep" = "$self_id" ] && continue
                local name="${dep##*/}"
                case "$dep" in
                    @rpath/*.dylib)
                        [ -e "$FW/$name" ] && continue
                        local src
                        src="$(find "$BREW_PREFIX/lib" "$BREW_PREFIX/opt" -name "$name" -print -quit 2>/dev/null || true)"
                        if [ -z "$src" ]; then
                            echo "Cannot find dependency $name required by $bin" >&2
                            exit 1
                        fi
                        cp -L "$src" "$FW/$name"
                        chmod u+w "$FW/$name"
                        install_name_tool -id "@executable_path/../Frameworks/$name" "$FW/$name"
                        changed=1
                        ;;
                    "$BREW_PREFIX"/*.dylib)
                        if [ ! -e "$FW/$name" ]; then
                            cp -L "$dep" "$FW/$name"
                            chmod u+w "$FW/$name"
                            install_name_tool -id "@executable_path/../Frameworks/$name" "$FW/$name"
                        fi
                        install_name_tool -change "$dep" "@executable_path/../Frameworks/$name" "$bin"
                        changed=1
                        ;;
                esac
            done < <(otool -L "$bin" | tail -n +2 | awk '{print $1}')
        done < <(find "$APP/Contents" -type f \( -name '*.dylib' -o -perm -u+x \) -exec sh -c 'file -b "$1" | grep -q Mach-O' _ {} \; -print)
    done
}
fix_deps

# Homebrew bottles target the macOS they were built on, so bundled libraries can need a
# newer macOS than the app's own deployment target (Info.plist says 10.13). Advertise the
# highest requirement so that older systems refuse to open the app with a clear message
# instead of failing in dyld.
min_macos() {
    # Read the whole output (no early exit) so otool never gets SIGPIPE under pipefail.
    otool -l "$1" | awk '/LC_BUILD_VERSION/ {b = 1} b && $1 == "minos" && m == "" {m = $2}
                         /LC_VERSION_MIN_MACOSX/ {v = 1} v && $1 == "version" && m == "" {m = $2}
                         END {if (m != "") print m}'
}
MIN_MACOS="$(find "$APP/Contents" -type f \( -name '*.dylib' -o -perm -u+x \) -exec sh -c 'file -b "$1" | grep -q Mach-O' _ {} \; -print |
    while IFS= read -r bin; do min_macos "$bin"; done | sort -V | tail -n 1)"
if [ -n "$MIN_MACOS" ]; then
    PLIST="$APP/Contents/Info.plist"
    /usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $MIN_MACOS" "$PLIST" 2>/dev/null ||
        /usr/libexec/PlistBuddy -c "Add :LSMinimumSystemVersion string $MIN_MACOS" "$PLIST"
    echo "LSMinimumSystemVersion: $MIN_MACOS"
fi

# Modifying binaries invalidates signatures; re-sign ad-hoc so Apple Silicon can launch it.
codesign --force --deep -s - "$APP"
codesign --verify --deep --strict "$APP"

rm -f "$BUILD_DIR/$APP_NAME.dmg"
hdiutil create -volname "$APP_NAME" -srcfolder "$APP" -ov -format UDZO "$BUILD_DIR/$APP_NAME.dmg"

echo "Built: $APP"
echo "Built: $BUILD_DIR/$APP_NAME.dmg"
