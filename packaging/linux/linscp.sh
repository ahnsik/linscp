#!/usr/bin/env bash
# LinSCP launcher for the portable / installed bundle.
#
#   linscp.sh [user@host[:port][/path]] [--scp] [-i keyfile]   start LinSCP
#   linscp.sh --check-deps                                      list missing system libraries
#
# Works through symlinks (e.g. ~/.local/bin/linscp -> <app dir>/linscp.sh).
set -euo pipefail

HERE="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
BIN="$HERE/bin/linscp"

# Libraries and Qt plugins shipped inside the bundle take precedence.
if [ -d "$HERE/lib" ]; then
    export LD_LIBRARY_PATH="$HERE/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
if [ -d "$HERE/plugins" ]; then
    export QT_PLUGIN_PATH="$HERE/plugins"
fi

if [ "${1:-}" = "--check-deps" ]; then
    missing="$(ldd "$BIN" 2>/dev/null | awk '/not found/ {print $1}' | sort -u || true)"
    if [ -d "$HERE/plugins/platforms" ]; then
        for p in "$HERE"/plugins/platforms/*.so; do
            [ -e "$p" ] || continue
            more="$(ldd "$p" 2>/dev/null | awk '/not found/ {print $1}' || true)"
            missing="$(printf '%s\n%s\n' "$missing" "$more" | sed '/^$/d' | sort -u)"
        done
    fi
    if [ -z "$missing" ]; then
        echo "LinSCP: all required libraries were found."
        exit 0
    fi
    echo "LinSCP: missing libraries:"
    # shellcheck disable=SC2086  # one library per word
    printf '  %s\n' $missing
    echo "Run the installer again with --deps to install them:  ./install.sh --deps"
    exit 1
fi

if [ ! -x "$BIN" ]; then
    echo "LinSCP: executable not found: $BIN" >&2
    exit 1
fi
exec "$BIN" "$@"
