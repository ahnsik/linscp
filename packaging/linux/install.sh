#!/usr/bin/env bash
# LinSCP installer (portable bundle).
#
#   ./install.sh                  install for the current user (no sudo needed)
#                                   app:      ~/.local/share/linscp
#                                   command:  ~/.local/bin/linscp
#                                   menu:     ~/.local/share/applications/linscp.desktop
#   ./install.sh --system         install for all users (asks for the sudo password)
#                                   app:      /opt/linscp
#                                   command:  /usr/local/bin/linscp
#                                   menu:     /usr/local/share/applications/linscp.desktop
#   options:
#     --deps            install missing runtime libraries with apt (asks for sudo)
#     --desktop-icon    also put a LinSCP icon on the desktop
#     --yes, -y         do not ask questions
#     --help, -h        show this help
set -euo pipefail

SRC="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
SCOPE=user
WANT_DEPS=0
DESKTOP_ICON=0
ASSUME_YES=0

say()  { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m경고:\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m오류:\033[0m %s\n' "$*" >&2; exit 1; }
ask()  {   # ask "question" -> 0 for yes
    [ "$ASSUME_YES" = 1 ] && return 0
    local a
    read -r -p "$1 [Y/n] " a || return 1
    case "$a" in [nN]*) return 1 ;; *) return 0 ;; esac
}
usage() { sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'; exit 0; }

ORIG_ARGS=("$@")
while [ $# -gt 0 ]; do
    case "$1" in
        --system)       SCOPE=system ;;
        --user)         SCOPE=user ;;
        --deps)         WANT_DEPS=1 ;;
        --desktop-icon) DESKTOP_ICON=1 ;;
        -y|--yes)       ASSUME_YES=1 ;;
        -h|--help)      usage ;;
        *) die "알 수 없는 옵션: $1  (도움말: ./install.sh --help)" ;;
    esac
    shift
done

[ -x "$SRC/bin/linscp" ] && [ -f "$SRC/BUILDINFO" ] || die "LinSCP 패키지 폴더에서 실행하세요 (bin/linscp, BUILDINFO 가 없습니다)."
# shellcheck disable=SC1091
. "$SRC/BUILDINFO"

# The user who asked for the install (also when re-run through sudo).
REAL_USER="${SUDO_USER:-$(id -un)}"
REAL_HOME="$(getent passwd "$REAL_USER" | cut -d: -f6)"
[ -n "$REAL_HOME" ] || REAL_HOME="$HOME"

# ------------------------------------------------------------------ checks
ARCH="$(uname -m)"
[ "$ARCH" = "$LINSCP_ARCH" ] || die "이 패키지는 $LINSCP_ARCH 용입니다 (현재 PC: $ARCH)."

glibc_version() { ldd --version 2>/dev/null | head -n1 | grep -oE '[0-9]+\.[0-9]+$' || echo 0; }
version_lt() { [ "$1" != "$2" ] && [ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | head -n1)" = "$1" ]; }
HAVE_GLIBC="$(glibc_version)"
if version_lt "$HAVE_GLIBC" "$LINSCP_GLIBC"; then
    warn "이 PC 의 glibc $HAVE_GLIBC 는 빌드한 시스템($LINSCP_BUILD_OS, glibc $LINSCP_GLIBC)보다 오래되어 실행되지 않을 수 있습니다."
    warn "가장 오래된 대상 Ubuntu 에서 패키지를 다시 만드세요 (README 의 '호환성' 참고)."
    ask "그래도 계속할까요?" || exit 1
fi

# Missing shared libraries -> Debian package names (soname libfoo.so.N -> libfooN, libfoo2.so.N -> libfoo2-N).
missing_libs() {
    local elf
    for elf in "$SRC/bin/linscp" "$SRC"/plugins/platforms/libqxcb.so; do
        [ -e "$elf" ] || continue
        LD_LIBRARY_PATH="$SRC/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ldd "$elf" 2>/dev/null | awk '/not found/ {print $1}'
    done | sort -u
}
soname_to_pkg() {
    local base num
    base="${1%%.so.*}"; num="${1##*.so.}"; num="${num%%.*}"
    base="$(printf '%s' "$base" | tr '[:upper:]' '[:lower:]')"
    case "$base" in *[0-9]) printf '%s-%s\n' "$base" "$num" ;; *) printf '%s%s\n' "$base" "$num" ;; esac
}
apt_candidate() {   # prints the installable package name (handles the Ubuntu 24.04 "t64" renames)
    local p
    for p in "$1" "${1}t64"; do
        if apt-cache show "$p" >/dev/null 2>&1; then echo "$p"; return 0; fi
    done
    return 1
}
install_deps() {
    local libs=("$@") pkgs=() lib pkg
    command -v apt-get >/dev/null || die "apt-get 이 없습니다. 아래 라이브러리를 직접 설치하세요: ${libs[*]}"
    for lib in "${libs[@]}"; do
        pkg="$(soname_to_pkg "$lib")"
        if pkg="$(apt_candidate "$pkg")"; then pkgs+=("$pkg"); else warn "$lib 에 해당하는 패키지를 찾지 못했습니다."; fi
    done
    # The Qt platform plugin is loaded at run time, ldd cannot see it.
    if [ ! -e "$SRC/plugins/platforms/libqxcb.so" ] && ! dpkg -s qt6-qpa-plugins >/dev/null 2>&1; then
        pkgs+=(qt6-qpa-plugins)
    fi
    [ ${#pkgs[@]} -gt 0 ] || return 0
    say "설치할 패키지: ${pkgs[*]}"
    local SUDO=""; [ "$(id -u)" -eq 0 ] || SUDO=sudo
    $SUDO apt-get update
    $SUDO apt-get install -y "${pkgs[@]}"
}

mapfile -t MISSING < <(missing_libs)
NEED_QPA=0
if [ ! -e "$SRC/plugins/platforms/libqxcb.so" ] && command -v dpkg >/dev/null && ! dpkg -s qt6-qpa-plugins >/dev/null 2>&1; then
    NEED_QPA=1
fi
if [ ${#MISSING[@]} -gt 0 ] || [ "$NEED_QPA" = 1 ]; then
    if [ ${#MISSING[@]} -gt 0 ]; then warn "없는 라이브러리: ${MISSING[*]}"; fi
    if [ "$NEED_QPA" = 1 ]; then warn "Qt 화면 플러그인 패키지(qt6-qpa-plugins)가 없습니다."; fi
    if [ "$WANT_DEPS" = 1 ] || ask "apt 로 필요한 패키지를 설치할까요? (sudo 비밀번호가 필요합니다)"; then
        install_deps "${MISSING[@]}"
        mapfile -t MISSING < <(missing_libs)
        [ ${#MISSING[@]} -eq 0 ] || die "여전히 없는 라이브러리: ${MISSING[*]}"
    else
        warn "필요한 라이브러리 없이 설치합니다. 나중에 ./install.sh --deps 로 다시 실행하세요."
    fi
fi

# ------------------------------------------------------------------ system install needs root
if [ "$SCOPE" = system ] && [ "$(id -u)" -ne 0 ]; then
    say "모든 사용자용 설치에는 관리자 권한이 필요합니다 (sudo)."
    exec sudo -- bash "$SRC/install.sh" "${ORIG_ARGS[@]}"
fi

if [ "$SCOPE" = system ]; then
    APP_DIR=/opt/linscp
    BIN_DIR=/usr/local/bin
    APPS_DIR=/usr/local/share/applications
    ICON_DIR=/usr/local/share/icons/hicolor/scalable/apps
else
    [ "$(id -u)" -ne 0 ] || die "root 로 사용자 설치를 하지 마세요. 일반 사용자로 ./install.sh 를 실행하거나 --system 을 쓰세요."
    DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
    APP_DIR="$DATA/linscp"
    BIN_DIR="$HOME/.local/bin"
    APPS_DIR="$DATA/applications"
    ICON_DIR="$DATA/icons/hicolor/scalable/apps"
fi

say "LinSCP $LINSCP_VERSION 설치 ($([ "$SCOPE" = system ] && echo '모든 사용자' || echo "사용자 $REAL_USER"))"

# ------------------------------------------------------------------ copy files
if [ -e "$APP_DIR" ]; then
    [ -f "$APP_DIR/BUILDINFO" ] || die "$APP_DIR 가 이미 있지만 LinSCP 설치 폴더가 아닙니다. 지우거나 옮긴 뒤 다시 실행하세요."
    say "이전 설치를 교체합니다: $APP_DIR"
    rm -rf "$APP_DIR"
fi
mkdir -p "$APP_DIR" "$BIN_DIR" "$APPS_DIR" "$ICON_DIR"
cp -a "$SRC/." "$APP_DIR/"
rm -f "$APP_DIR/install.sh"
chmod 755 "$APP_DIR/linscp.sh" "$APP_DIR/uninstall.sh" "$APP_DIR/bin/linscp"

MANIFEST="$APP_DIR/.install-manifest"
: > "$MANIFEST"
echo "SCOPE=$SCOPE" >> "$MANIFEST"

# small wrapper instead of a symlink: keeps working even if links are not supported
rm -f "$BIN_DIR/linscp"
printf '#!/bin/sh\n# LinSCP command (created by install.sh)\nexec "%s/linscp.sh" "$@"\n' "$APP_DIR" > "$BIN_DIR/linscp"
chmod 755 "$BIN_DIR/linscp"
echo "FILE=$BIN_DIR/linscp" >> "$MANIFEST"

install -m 644 "$SRC/share/linscp.svg" "$ICON_DIR/linscp.svg"
echo "FILE=$ICON_DIR/linscp.svg" >> "$MANIFEST"

DESKTOP_FILE="$APPS_DIR/linscp.desktop"
cat > "$DESKTOP_FILE" <<EOF
[Desktop Entry]
Type=Application
Name=LinSCP
GenericName=SFTP/SCP Client
GenericName[ko]=SFTP/SCP 클라이언트
Comment=Transfer files over SFTP/SCP with local and SSH terminals
Comment[ko]=SFTP/SCP 파일 전송과 로컬·SSH 터미널
Exec=$BIN_DIR/linscp %u
TryExec=$APP_DIR/bin/linscp
Icon=linscp
Terminal=false
Categories=Network;FileTransfer;Utility;Qt;
MimeType=x-scheme-handler/sftp;x-scheme-handler/scp;
Keywords=sftp;scp;ssh;ftp;transfer;terminal;
StartupWMClass=linscp
EOF
chmod 644 "$DESKTOP_FILE"
echo "FILE=$DESKTOP_FILE" >> "$MANIFEST"

if [ "$DESKTOP_ICON" = 1 ]; then
    if [ "$(id -u)" -eq 0 ]; then
        DESK="$(sudo -u "$REAL_USER" xdg-user-dir DESKTOP 2>/dev/null || true)"
    else
        DESK="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
    fi
    [ -n "$DESK" ] || DESK="$REAL_HOME/Desktop"
    if [ -d "$DESK" ]; then
        install -m 755 "$DESKTOP_FILE" "$DESK/linscp.desktop"
        [ "$(id -u)" -ne 0 ] || chown "$REAL_USER": "$DESK/linscp.desktop"
        # GNOME / Xfce only launch desktop icons that are marked trusted.
        if command -v gio >/dev/null; then
            if [ "$(id -u)" -eq 0 ]; then
                sudo -u "$REAL_USER" gio set "$DESK/linscp.desktop" metadata::trusted true 2>/dev/null || true
            else
                gio set "$DESK/linscp.desktop" metadata::trusted true 2>/dev/null || true
            fi
        fi
        echo "FILE=$DESK/linscp.desktop" >> "$MANIFEST"
    else
        warn "바탕 화면 폴더를 찾지 못해 바탕 화면 아이콘은 건너뜁니다."
    fi
fi

command -v update-desktop-database >/dev/null && update-desktop-database -q "$APPS_DIR" 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t -f "$(dirname "$(dirname "$ICON_DIR")")" 2>/dev/null || true

# ------------------------------------------------------------------ PATH (user install)
PATH_NOTE=""
if [ "$SCOPE" = user ]; then
    case ":$PATH:" in
        *":$BIN_DIR:"*) ;;
        *)
            MARK="# added by LinSCP installer"
            for rc in "$HOME/.bashrc" "$HOME/.zshrc"; do
                [ -f "$rc" ] || [ "$rc" = "$HOME/.bashrc" ] || continue
                if ! grep -qF "$MARK" "$rc" 2>/dev/null; then
                    # shellcheck disable=SC2016  # $HOME/$PATH are meant to expand when .bashrc runs
                    printf '\n%s\nexport PATH="$HOME/.local/bin:$PATH" %s\n' "$MARK" "$MARK" >> "$rc"
                fi
            done
            PATH_NOTE="새 터미널을 열면(또는 'source ~/.bashrc' 후) 'linscp' 명령을 쓸 수 있습니다."
            ;;
    esac

    # remember every rc file carrying our PATH line (also ones added by an earlier install)
    for rc in "$HOME/.bashrc" "$HOME/.zshrc"; do
        if grep -qF "# added by LinSCP installer" "$rc" 2>/dev/null; then echo "RCFILE=$rc" >> "$MANIFEST"; fi
    done
fi

# ------------------------------------------------------------------ done
echo
say "설치 완료!"
echo "   실행 방법 1:  프로그램 메뉴 → 인터넷(Network) → LinSCP"
echo "   실행 방법 2:  터미널에서  linscp   (또는 linscp user@host)"
echo "   직접 실행:    $APP_DIR/linscp.sh"
if [ -n "$PATH_NOTE" ]; then echo "   참고: $PATH_NOTE"; fi
echo "   제거:         $APP_DIR/uninstall.sh"
if [ ${#MISSING[@]} -gt 0 ]; then
    warn "필요한 라이브러리가 아직 없어 실행되지 않을 수 있습니다: $APP_DIR/linscp.sh --check-deps"
fi
exit 0
