#!/usr/bin/env bash
# Build LinSCP and create distributable Linux packages in ./dist
#
#   packaging/linux/make-package.sh [options]
#
#   (no option)      everything: .deb + portable bundle (.tar.gz) + one-file installer (.run)
#   --deb            only the .deb package (dependencies resolved by apt)
#   --portable       only the portable bundle (.tar.gz + .run)
#   --system-qt      portable bundle WITHOUT Qt/libssh2/libvterm inside (small; the target
#                    installs them with apt: ./install.sh --deps)
#   --no-build       reuse an existing build directory
#   --build-dir DIR  build directory (default: build/package)
#   --maintainer "Name <email>"   Maintainer field of the .deb
#   -h, --help
#
# Run it on the OLDEST Ubuntu release you want to support (see README, 호환성).
set -euo pipefail

ROOT="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/../.." && pwd)"
PKG_SRC="$ROOT/packaging/linux"
BUILD="$ROOT/build/package"
DIST="$ROOT/dist"
DO_DEB=1
DO_PORTABLE=1
BUNDLE_LIBS=1
DO_BUILD=1
MAINTAINER=""

say()  { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33mwarning:\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --deb)        DO_DEB=1; DO_PORTABLE=0 ;;
        --portable)   DO_PORTABLE=1; DO_DEB=0 ;;
        --system-qt)  BUNDLE_LIBS=0 ;;
        --no-build)   DO_BUILD=0 ;;
        --build-dir)  BUILD="$(readlink -f "$2")"; shift ;;
        --maintainer) MAINTAINER="$2"; shift ;;
        -h|--help)    sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $1" ;;
    esac
    shift
done

# ------------------------------------------------------------------ prerequisites
need() { command -v "$1" >/dev/null || die "'$1' is required ($2)"; }
need cmake "sudo apt install cmake"
need ldd   "libc-bin"
need tar   "tar"
if [ "$DO_DEB" = 1 ]; then
    need cpack "comes with cmake"
    need dpkg-shlibdeps "sudo apt install dpkg-dev"
fi

APP_VERSION="$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\+\([0-9.]\+\).*/\1/p' "$ROOT/CMakeLists.txt" | head -n1)"
[ -n "$APP_VERSION" ] || die "cannot read VERSION from CMakeLists.txt"
ARCH="$(uname -m)"
# shellcheck disable=SC1091
. /etc/os-release
OS_TAG="${ID:-linux}${VERSION_ID:-}"
OS_NAME="${PRETTY_NAME:-$OS_TAG}"
GLIBC="$(ldd --version | head -n1 | grep -oE '[0-9]+\.[0-9]+$')"

say "LinSCP $APP_VERSION  ($OS_NAME, $ARCH, glibc $GLIBC)"
mkdir -p "$DIST"

# ------------------------------------------------------------------ build
if [ "$DO_BUILD" = 1 ]; then
    GEN=()
    command -v ninja >/dev/null && GEN=(-G Ninja)
    CFG=(-DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DLINSCP_BUILD_TESTS=OFF)
    [ -n "$MAINTAINER" ] && CFG+=("-DLINSCP_MAINTAINER=$MAINTAINER")
    say "configure: $BUILD"
    cmake -S "$ROOT" -B "$BUILD" "${GEN[@]}" "${CFG[@]}"
    say "build"
    cmake --build "$BUILD" --parallel "$(nproc)"
fi
EXE="$BUILD/linscp"
[ -x "$EXE" ] || die "executable not found: $EXE (build first or drop --no-build)"

# ------------------------------------------------------------------ .deb
if [ "$DO_DEB" = 1 ]; then
    say "create .deb (cpack)"
    ( cd "$BUILD" && cpack -G DEB -B "$DIST/.cpack" )
    DEB="$(ls -t "$DIST"/.cpack/linscp_*.deb | head -n1)"
    mv -f "$DEB" "$DIST/"
    DEB="$DIST/$(basename "$DEB")"
    rm -rf "$DIST/.cpack"
    say "deb: $DEB"
    dpkg-deb -f "$DEB" Package Version Architecture Depends | sed 's/^/     /'
fi

# ------------------------------------------------------------------ portable bundle
if [ "$DO_PORTABLE" = 1 ]; then
    SUFFIX=""
    [ "$BUNDLE_LIBS" = 1 ] || SUFFIX="-systemqt"
    NAME="linscp-$APP_VERSION-$OS_TAG-$ARCH$SUFFIX"
    STAGE="$DIST/$NAME"
    say "stage portable bundle: $STAGE"
    rm -rf "$STAGE"
    mkdir -p "$STAGE/bin" "$STAGE/share"
    install -m 755 "$EXE" "$STAGE/bin/linscp"
    command -v strip >/dev/null && strip --strip-unneeded "$STAGE/bin/linscp" || true
    install -m 644 "$ROOT/resources/icons/app.svg" "$STAGE/share/linscp.svg"
    install -m 644 "$ROOT/README.md" "$STAGE/share/README.md"
    install -m 755 "$PKG_SRC/linscp.sh" "$PKG_SRC/install.sh" "$PKG_SRC/uninstall.sh" "$STAGE/"
    install -m 644 "$PKG_SRC/INSTALL.txt" "$STAGE/"

    if [ "$BUNDLE_LIBS" = 1 ]; then
        # --- Qt plugins
        QT_PLUGINS=""
        for q in qtpaths6 qtpaths /usr/lib/qt6/bin/qtpaths6 /usr/lib/qt6/bin/qtpaths; do
            if command -v "$q" >/dev/null 2>&1; then
                QT_PLUGINS="$("$q" --query QT_INSTALL_PLUGINS 2>/dev/null || true)"
                [ -d "$QT_PLUGINS" ] && break
            fi
        done
        if [ ! -d "$QT_PLUGINS" ]; then
            QTCORE="$(ldd "$EXE" | awk '/libQt6Core\.so/ {print $3}')"
            QT_PLUGINS="$(dirname "$(readlink -f "$QTCORE")")/qt6/plugins"
        fi
        [ -d "$QT_PLUGINS/platforms" ] || die "Qt plugin directory not found (tried $QT_PLUGINS)"
        say "Qt plugins: $QT_PLUGINS"

        copy_plugins() {   # copy_plugins <subdir> [glob...]
            local sub="$1"; shift
            [ -d "$QT_PLUGINS/$sub" ] || return 0
            mkdir -p "$STAGE/plugins/$sub"
            local g f
            for g in "${@:-*.so}"; do
                for f in "$QT_PLUGINS/$sub"/$g; do
                    [ -e "$f" ] && cp -L "$f" "$STAGE/plugins/$sub/"
                done
            done
            rmdir --ignore-fail-on-non-empty "$STAGE/plugins/$sub"
        }
        copy_plugins platforms libqxcb.so 'libqwayland*.so' libqoffscreen.so
        copy_plugins xcbglintegrations
        copy_plugins platforminputcontexts      # ibus / fcitx (Korean input)
        copy_plugins platformthemes
        copy_plugins imageformats libqsvg.so libqgif.so libqjpeg.so libqico.so libqwebp.so
        copy_plugins iconengines
        copy_plugins egldeviceintegrations
        copy_plugins wayland-shell-integration
        copy_plugins wayland-decoration-client
        copy_plugins wayland-graphics-integration-client

        # --- shared libraries (everything except the base system every Ubuntu desktop has)
        EXCLUDE='^(linux-vdso|ld-linux|libc|libm|libdl|libpthread|librt|libresolv|libutil|libnsl|libanl|libgcc_s|libstdc\+\+'
        EXCLUDE+='|libGL|libGLX|libGLdispatch|libEGL|libOpenGL|libGLESv2|libgbm|libdrm.*|libvulkan'
        EXCLUDE+='|libX11|libX11-xcb|libXext|libXrender|libXi|libXfixes|libXcursor|libXrandr|libXinerama|libXau|libXdmcp|libXcomposite|libXdamage|libxshmfence|libxcb'
        EXCLUDE+='|libwayland-.*|libfontconfig|libfreetype|libharfbuzz|libpng16|libbrotli.*|libgraphite2|libexpat|libz|libbz2|liblzma|libzstd|liblz4'
        EXCLUDE+='|libglib-2\.0|libgobject-2\.0|libgio-2\.0|libgmodule-2\.0|libgthread-2\.0|libffi|libpcre2-8|libmount|libblkid|libselinux|libuuid'
        EXCLUDE+='|libdbus-1|libsystemd|libudev|libcap|libgcrypt|libgpg-error|libbsd|libmd|libssl|libcrypto|libkrb5.*|libk5crypto|libgssapi.*|libcom_err|libkeyutils'
        EXCLUDE+='|libgtk-3|libgdk-3|libatk.*|libatspi|libpango.*|libcairo.*|libgdk_pixbuf.*|libepoxy|libfribidi|libthai|libdatrie|libxml2|libasound|libpulse.*'
        EXCLUDE+=')\.so'
        mkdir -p "$STAGE/lib"
        ELFS=("$STAGE/bin/linscp")
        while IFS= read -r -d '' f; do ELFS+=("$f"); done < <(find "$STAGE/plugins" -name '*.so' -print0)
        for elf in "${ELFS[@]}"; do
            ldd "$elf" | awk '$2 == "=>" && $3 ~ /^\// {print $3}'
        done | sort -u | while IFS= read -r lib; do
            base="$(basename "$lib")"
            if printf '%s\n' "$base" | grep -qE "$EXCLUDE"; then continue; fi
            [ -e "$STAGE/lib/$base" ] || cp -L "$lib" "$STAGE/lib/$base"
        done
        if command -v strip >/dev/null; then
            find "$STAGE/lib" "$STAGE/plugins" -name '*.so*' -exec strip --strip-unneeded {} + 2>/dev/null || true
        fi
        # bundled plugins only (never mix with a different system Qt)
        printf '[Paths]\nPrefix = ..\nPlugins = plugins\n' > "$STAGE/bin/qt.conf"
        say "bundled $(find "$STAGE/lib" -name '*.so*' | wc -l) libraries, $(find "$STAGE/plugins" -name '*.so' | wc -l) plugins"
    fi

    cat > "$STAGE/BUILDINFO" <<EOF
LINSCP_VERSION="$APP_VERSION"
LINSCP_ARCH="$ARCH"
LINSCP_BUILD_OS="$OS_NAME"
LINSCP_GLIBC="$GLIBC"
LINSCP_BUNDLED_LIBS="$([ "$BUNDLE_LIBS" = 1 ] && echo yes || echo no)"
LINSCP_BUILD_DATE="$(date -u +%Y-%m-%d)"
EOF

    # --- smoke test: the bundle must find every library and start (offscreen)
    say "check bundle"
    if ! "$STAGE/linscp.sh" --check-deps; then
        [ "$BUNDLE_LIBS" = 1 ] && die "bundle is incomplete"
    fi
    if [ -e "$STAGE/plugins/platforms/libqoffscreen.so" ] || [ "$BUNDLE_LIBS" = 0 ]; then
        out="$(QT_QPA_PLATFORM=offscreen timeout 20 "$STAGE/linscp.sh" --version 2>&1 || true)"
        case "$out" in
            *"$APP_VERSION"*) say "smoke test OK: $out" ;;
            *) die "smoke test failed: $out" ;;
        esac
    fi

    say "create $NAME.tar.gz"
    tar -C "$DIST" --owner=0 --group=0 -czf "$DIST/$NAME.tar.gz" "$NAME"

    say "create $NAME.run (one-file installer)"
    {
        cat <<'EOF'
#!/usr/bin/env bash
# LinSCP one-file installer.  Usage:  bash linscp-*.run [--system] [--deps] [--desktop-icon] [-y]
set -e
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
LINE="$(awk '/^__LINSCP_ARCHIVE__$/ {print NR + 1; exit 0}' "$0")"
tail -n +"$LINE" "$0" | tar -xz -C "$TMP"
bash "$TMP"/*/install.sh "$@"
exit $?
__LINSCP_ARCHIVE__
EOF
        cat "$DIST/$NAME.tar.gz"
    } > "$DIST/$NAME.run"
    chmod 755 "$DIST/$NAME.run"
    rm -rf "$STAGE"
fi

# ------------------------------------------------------------------ checksums
( cd "$DIST" && sha256sum ./*.deb ./*.tar.gz ./*.run 2>/dev/null | sed 's# \./# #' > SHA256SUMS ) || true
echo
say "done. Files in $DIST:"
ls -lh "$DIST" | sed '1d; s/^/     /'
