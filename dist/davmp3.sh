#!/bin/bash
# DavMP3 launcher: can be started from any directory (also through a symlink).
DIR="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"
cd "$DIR" || exit 1
# Unpacking can drop the execute bit; restore it every launch.
chmod +x "$DIR/davmp3" "$DIR/davmp3d" "$DIR/davmp3ctl" 2>/dev/null
export HOME="${HOME:-/home/ark}"
export DAVMP3_ASSETS="$DIR/assets"
# KMSDRM + GLES like the other SDL apps on DavOS; override by exporting SDL_VIDEODRIVER first.
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-KMSDRM}"
export LD_LIBRARY_PATH="$DIR/lib:$LD_LIBRARY_PATH"
LOG="$DIR/davmp3.stderr.log"
[ -w "$DIR" ] || LOG="$HOME/.local/share/DavMP3/davmp3.stderr.log"
mkdir -p "$(dirname "$LOG")"
exec "$DIR/davmp3" "$@" 2>>"$LOG"
