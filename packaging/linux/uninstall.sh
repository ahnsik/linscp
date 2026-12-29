#!/usr/bin/env bash
# LinSCP uninstaller. Lives in the installation folder:
#   ~/.local/share/linscp/uninstall.sh     (user install)
#   /opt/linscp/uninstall.sh               (system install, asks for sudo)
#
#   --purge     also delete your LinSCP settings and saved sites (~/.config/LinSCP)
#   --yes, -y   do not ask
set -euo pipefail

APP_DIR="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
MANIFEST="$APP_DIR/.install-manifest"
PURGE=0
ASSUME_YES=0
ORIG_ARGS=("$@")
for a in "$@"; do
    case "$a" in
        --purge)   PURGE=1 ;;
        -y|--yes)  ASSUME_YES=1 ;;
        -h|--help) sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        *) echo "알 수 없는 옵션: $a" >&2; exit 1 ;;
    esac
done

[ -f "$MANIFEST" ] && [ -f "$APP_DIR/BUILDINFO" ] || { echo "LinSCP 설치 폴더가 아닙니다: $APP_DIR" >&2; exit 1; }
SCOPE="$(sed -n 's/^SCOPE=//p' "$MANIFEST")"

if [ "$SCOPE" = system ] && [ "$(id -u)" -ne 0 ]; then
    echo "모든 사용자용 설치를 지우려면 관리자 권한이 필요합니다 (sudo)."
    exec sudo -- bash "$APP_DIR/uninstall.sh" "${ORIG_ARGS[@]}"
fi

if [ "$ASSUME_YES" != 1 ]; then
    read -r -p "LinSCP 를 제거할까요? ($APP_DIR) [y/N] " ans || exit 1
    case "$ans" in [yY]*) ;; *) echo "취소했습니다."; exit 0 ;; esac
fi

# files created by install.sh
while IFS= read -r line; do
    case "$line" in
        FILE=*)
            f="${line#FILE=}"
            if [ -e "$f" ] || [ -L "$f" ]; then rm -f -- "$f" && echo "삭제: $f"; fi
            ;;
        RCFILE=*)
            rc="${line#RCFILE=}"
            if [ -f "$rc" ]; then
                tmp="$(mktemp)"
                grep -vF "# added by LinSCP installer" "$rc" > "$tmp" || true
                cat "$tmp" > "$rc" && rm -f "$tmp"
                echo "PATH 설정 제거: $rc"
            fi
            ;;
    esac
done < "$MANIFEST"

for d in /usr/local/share/applications "${XDG_DATA_HOME:-$HOME/.local/share}/applications"; do
    if [ -d "$d" ] && command -v update-desktop-database >/dev/null; then
        update-desktop-database -q "$d" 2>/dev/null || true
    fi
done

if [ "$PURGE" = 1 ]; then
    REAL_USER="${SUDO_USER:-$(id -un)}"
    REAL_HOME="$(getent passwd "$REAL_USER" | cut -d: -f6)"
    if [ -n "$REAL_HOME" ] && [ -d "$REAL_HOME/.config/LinSCP" ]; then
        rm -rf -- "$REAL_HOME/.config/LinSCP"
        echo "설정 삭제: $REAL_HOME/.config/LinSCP"
    fi
fi

case "$APP_DIR" in
    /opt/linscp|*/.local/share/linscp|*/linscp) rm -rf -- "$APP_DIR" && echo "삭제: $APP_DIR" ;;
    *) echo "안전을 위해 폴더는 직접 지우세요: $APP_DIR" ;;
esac
echo "LinSCP 를 제거했습니다."
