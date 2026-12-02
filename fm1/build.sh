#!/bin/sh
# SPDX-License-Identifier: MIT
# GlyphBox for the M-VAVE FM-1: builds fm1/app on fm1-base (Linux or WSL).
#   sh fm1/build.sh [build.py options]      e.g. --host (the host simulator), --release 0.1
# fm1-base is fm1/base (sh fm1/setup.sh), or FM1_BASE; the JieLi toolchain is JIELI_TOOLCHAIN or fm1-base's
# .toolchain/jieli. Output: fm1/app/build/glyphbox.fwsc, the package the FM-1 installs (identity FM-1_639).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
base=${FM1_BASE:-"$here/base"}
[ -d "$base/tools" ] || { echo "build: no fm1-base at $base (sh fm1/setup.sh, or set FM1_BASE)" >&2; exit 1; }
python="$base/.venv/bin/python"
[ -x "$python" ] || python=python3
# fm1-base's bitmap font set (Terminus) for its own screens: no FriBiDi needed. GlyphBox draws in Torrent.
export X0X_FONTSET=${X0X_FONTSET:-terminus}
# The package identity FM-1_639 (GLYPHBOX_IDENTITY for another): M-VAVE's updater, M-UPGRADE, installs it as well as
# fm1-base's installers (app/tools/build_identity.py says why)
exec "$python" "$here/app/tools/build_identity.py" "$base" "${GLYPHBOX_IDENTITY:-FM-1_639}" "$here/app" --no-ble "$@"
