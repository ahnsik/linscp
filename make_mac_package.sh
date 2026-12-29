#!/usr/bin/env bash
# Package an existing macOS build without modifying the original app bundle.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="$ROOT/build/macos-release"
DIST="$ROOT/dist"
APP=""
DEPLOY="${MACDEPLOYQT:-}"
DO_BUILD=0
WORK=""

say() { printf '==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "required tool not found: $1"; }
value() { [ "$#" -ge 2 ] && [ -n "$2" ] || die "$1 requires a value"; }
absolute() {
    case "$1" in
        /*) printf '%s\n' "$1" ;;
        *) printf '%s/%s\n' "$PWD" "$1" ;;
    esac
}
usage() {
    cat <<'EOF'
Usage: ./make_mac_package.sh [options]

Create a self-contained LinSCP .pkg installer and .dmg in dist/.
The installer installs /Applications/LinSCP.app. No Homebrew is needed
on the recipient's Mac. Run on macOS with the Qt version used to build.

  --app PATH          Existing LinSCP.app (default: build/macos-release/LinSCP.app)
  --build-dir PATH    Build directory (default: build/macos-release)
  --build             Rebuild the existing CMake build before packaging
  --output-dir PATH   Output directory (default: dist)
  --macdeployqt PATH  Qt deployment tool (also accepts MACDEPLOYQT environment variable)
  -h, --help          Show this help

By default the existing build is reused and is never modified.
Packages use ad-hoc app signing, not Developer ID signing/notarization.
Only the CPU architecture(s) and minimum macOS supported by the built
app AND its bundled libraries can be supported on the recipient's Mac.
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --app) value "$@"; APP="$(absolute "$2")"; shift ;;
        --build-dir) value "$@"; BUILD="$(absolute "$2")"; shift ;;
        --build) DO_BUILD=1 ;;
        --output-dir) value "$@"; DIST="$(absolute "$2")"; shift ;;
        --macdeployqt) value "$@"; DEPLOY="$2"; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown option: $1 (see --help)" ;;
    esac
    shift
done

[ "$(uname -s)" = Darwin ] || die "macOS is required to create this package"
for tool in ditto pkgbuild hdiutil plutil otool lipo codesign install_name_tool shasum file; do
    need "$tool"
done
PLISTBUDDY=/usr/libexec/PlistBuddy
[ -x "$PLISTBUDDY" ] || die "PlistBuddy is required"

if [ "$DO_BUILD" = 1 ]; then
    need cmake
    [ -f "$BUILD/CMakeCache.txt" ] || die "configure first: cmake --preset macos-release"
    say "Rebuild: $BUILD"
    cmake --build "$BUILD" --config Release --parallel
fi
[ -n "$APP" ] || APP="$BUILD/LinSCP.app"
[ -d "$APP/Contents" ] || die "app not found: $APP (build first or use --app)"
PLIST="$APP/Contents/Info.plist"
plutil -lint "$PLIST" >/dev/null
EXE_NAME="$("$PLISTBUDDY" -c 'Print :CFBundleExecutable' "$PLIST")"
VERSION="$("$PLISTBUDDY" -c 'Print :CFBundleShortVersionString' "$PLIST")"
IDENTIFIER="$("$PLISTBUDDY" -c 'Print :CFBundleIdentifier' "$PLIST")"
[[ "$VERSION" =~ ^[0-9]+(\.[0-9]+){0,2}$ ]] || die "invalid bundle version: $VERSION"
case "$EXE_NAME" in ""|*/*) die "invalid bundle executable: $EXE_NAME" ;; esac
[ -x "$APP/Contents/MacOS/$EXE_NAME" ] || die "bundle executable is missing"
[ -n "$IDENTIFIER" ] || die "bundle identifier is missing"
ARCHS="$(lipo -archs "$APP/Contents/MacOS/$EXE_NAME")"
ARCH_TAG="$(printf '%s\n' "$ARCHS" | tr ' ' '-')"

# Prefer Qt from the build cache over an unrelated Qt installation in PATH.
if [ -z "$DEPLOY" ] && [ -f "$BUILD/CMakeCache.txt" ]; then
    QT_DIR="$(sed -n 's/^Qt6_DIR:PATH=//p' "$BUILD/CMakeCache.txt")"
    if [ -n "$QT_DIR" ] && [ -x "$QT_DIR/../../../bin/macdeployqt" ]; then
        DEPLOY="$QT_DIR/../../../bin/macdeployqt"
    fi
fi
if [ -z "$DEPLOY" ]; then
    for candidate in \
        "${QTDIR:-/nonexistent}/bin/macdeployqt" \
        /opt/homebrew/opt/qt/bin/macdeployqt \
        /usr/local/opt/qt/bin/macdeployqt; do
        if [ -x "$candidate" ]; then DEPLOY="$candidate"; break; fi
    done
fi
[ -n "$DEPLOY" ] || DEPLOY=macdeployqt
need "$DEPLOY"

mkdir -p "$DIST"
DIST="$(cd "$DIST" && pwd)"
WORK="$(mktemp -d "$DIST/.mac-package.XXXXXX")"
cleanup() {
    if [ -n "$WORK" ] && [ -d "$WORK" ]; then
        case "$WORK" in
            "$DIST"/.mac-package.*) rm -rf "$WORK" ;;
        esac
    fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
STAGED="$WORK/payload/Applications/LinSCP.app"
mkdir -p "$(dirname "$STAGED")"
say "Copy app (original remains unchanged): $APP"
ditto "$APP" "$STAGED"
say "Bundle Qt plugins and non-system libraries using $DEPLOY"
"$DEPLOY" "$STAGED" -always-overwrite -no-strip -verbose=1
[ -f "$STAGED/Contents/PlugIns/platforms/libqcocoa.dylib" ] ||
    die "Qt Cocoa platform plugin was not bundled"

# Remove build-machine search paths and reject unresolved library references.
MACHOS=()
while IFS= read -r -d '' binary; do
    if file -b "$binary" | grep -q 'Mach-O'; then MACHOS+=("$binary"); fi
done < <(find "$STAGED/Contents" -type f -print0)
[ "${#MACHOS[@]}" -gt 0 ] || die "no Mach-O binaries found in bundle"
rpaths() {
    otool -l "$1" | awk '
        $1 == "cmd" { rpath = ($2 == "LC_RPATH") }
        rpath && $1 == "path" { sub(/^[ \t]*path /, ""); sub(/ \(offset [0-9]+\)$/, ""); print; rpath = 0 }
    '
}
dependencies() {
    # LC_ID_DYLIB is the library's own identity, not a runtime dependency.
    otool -l "$1" | awk '
        $1 == "cmd" { load = ($2 ~ /^LC_(LOAD_DYLIB|LOAD_WEAK_DYLIB|REEXPORT_DYLIB|LOAD_UPWARD_DYLIB)$/) }
        load && $1 == "name" { sub(/^[ \t]*name /, ""); sub(/ \(offset [0-9]+\)$/, ""); print; load = 0 }
    '
}
for binary in "${MACHOS[@]}"; do
    while IFS= read -r rpath; do
        case "$rpath" in
            /System/Library/*|/usr/lib/*) ;;
            /*) install_name_tool -delete_rpath "$rpath" "$binary" ;;
        esac
    done < <(rpaths "$binary" | sort -u)
done

MAIN="$STAGED/Contents/MacOS/$EXE_NAME"
resolve_path() {
    local entry="$1" loader="$2"
    case "$entry" in
        @loader_path/*) printf '%s/%s\n' "$(dirname "$loader")" "${entry#@loader_path/}" ;;
        @executable_path/*) printf '%s/%s\n' "$(dirname "$MAIN")" "${entry#@executable_path/}" ;;
        @loader_path) dirname "$loader" ;;
        @executable_path) dirname "$MAIN" ;;
        /*) printf '%s\n' "$entry" ;;
        *) return 1 ;;
    esac
}
for binary in "${MACHOS[@]}"; do
    for arch in $ARCHS; do
        lipo "$binary" -verify_arch "$arch" >/dev/null 2>&1 ||
            die "bundled binary does not support $arch: $binary"
    done
    while IFS= read -r dependency; do
        case "$dependency" in
            /System/Library/*|/usr/lib/*) continue ;;
            /*) die "non-portable dependency in $binary: $dependency" ;;
            @rpath/*)
                found=0
                while IFS= read -r search_path; do
                    expanded="$(resolve_path "$search_path" "$binary" || true)"
                    if [ -n "$expanded" ] && [ -e "$expanded/${dependency#@rpath/}" ]; then
                        found=1; break
                    fi
                done < <(rpaths "$binary")
                if [ "$found" = 0 ]; then
                    while IFS= read -r search_path; do
                        expanded="$(resolve_path "$search_path" "$MAIN" || true)"
                        if [ -n "$expanded" ] && [ -e "$expanded/${dependency#@rpath/}" ]; then
                            found=1; break
                        fi
                    done < <(rpaths "$MAIN")
                fi
                [ "$found" = 1 ] || die "unresolved dependency in $binary: $dependency"
                ;;
            @loader_path/*|@executable_path/*)
                expanded="$(resolve_path "$dependency" "$binary")"
                [ -e "$expanded" ] || die "missing dependency in $binary: $dependency"
                ;;
            *) die "unsupported dependency in $binary: $dependency" ;;
        esac
    done < <(dependencies "$binary")
done

say "Ad-hoc sign and verify the self-contained app"
codesign --force --deep --sign - "$STAGED"
codesign --verify --deep --strict "$STAGED"
say "Smoke test with build-machine Qt/library overrides removed"
SMOKE="$(env -u DYLD_LIBRARY_PATH -u DYLD_FRAMEWORK_PATH -u DYLD_FALLBACK_LIBRARY_PATH \
    -u DYLD_FALLBACK_FRAMEWORK_PATH -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH \
    QT_QPA_PLATFORM=cocoa "$MAIN" --version)"
case "$SMOKE" in *"$VERSION"*) say "$SMOKE" ;; *) die "version smoke test failed: $SMOKE" ;; esac

NAME="LinSCP-$VERSION-macos-$ARCH_TAG"
PKG="$WORK/$NAME.pkg"
say "Create installer for /Applications/LinSCP.app"
# Treat the entire app as one component, not independently relocatable frameworks.
cat > "$WORK/components.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
  <dict>
    <key>RootRelativeBundlePath</key><string>Applications/LinSCP.app</string>
    <key>BundleHasStrictIdentifier</key><true/>
    <key>BundleIsRelocatable</key><false/>
    <key>BundleIsVersionChecked</key><true/>
    <key>BundleOverwriteAction</key><string>upgrade</string>
  </dict>
</array>
</plist>
EOF
pkgbuild --root "$WORK/payload" --component-plist "$WORK/components.plist" \
    --identifier "$IDENTIFIER.installer" --version "$VERSION" \
    --install-location / --ownership recommended "$PKG"

mkdir -p "$WORK/dmg"
ditto "$STAGED" "$WORK/dmg/LinSCP.app"
ln -s /Applications "$WORK/dmg/Applications"
ditto "$PKG" "$WORK/dmg/$NAME.pkg"
cat > "$WORK/dmg/INSTALL.txt" <<EOF
LinSCP $VERSION for macOS ($ARCHS)

Choose ONE installation method:
1. Open $NAME.pkg and follow the installer. Administrator approval is required.
2. Drag LinSCP.app to the Applications shortcut.

Quit an existing LinSCP before replacing it. Start it from Applications.
Qt and non-system libraries are included; no Homebrew is needed.
Uninstall by removing /Applications/LinSCP.app. User settings are not removed.

This build is ad-hoc signed, not Developer ID signed or notarized.
macOS may block downloaded copies. Only for a build you trust, use
System Settings > Privacy & Security > Open Anyway if macOS permits it.
Do not disable Gatekeeper. Public distribution should use Developer ID
Application/Installer certificates and Apple notarization.

The app supports only $ARCHS and the minimum macOS required by all bundled
binaries, including Qt. The CMake deployment target alone is not a guarantee.
Build with dependencies supporting the oldest macOS you intend to support.
EOF
say "Create disk image"
hdiutil create -volname "LinSCP $VERSION" -srcfolder "$WORK/dmg" \
    -format UDZO -ov "$WORK/$NAME.dmg"
hdiutil verify "$WORK/$NAME.dmg"
mv -f "$PKG" "$DIST/$NAME.pkg"
mv -f "$WORK/$NAME.dmg" "$DIST/$NAME.dmg"
(cd "$DIST" && shasum -a 256 "$NAME.pkg" "$NAME.dmg" > "$NAME-SHA256SUMS.txt")
say "Done:"
printf '  %s\n' "$DIST/$NAME.pkg" "$DIST/$NAME.dmg" "$DIST/$NAME-SHA256SUMS.txt"
