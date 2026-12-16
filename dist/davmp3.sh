#!/bin/bash
# DavMP3 launcher. Install location: /opt/davmp3
DIR="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
cd "$DIR" || exit 1
export HOME="${HOME:-/home/ark}"
export DAVMP3_ASSETS="$DIR/assets"
# KMSDRM + GLES like the other SDL apps on DavOS; override by exporting SDL_VIDEODRIVER first.
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-KMSDRM}"
export LD_LIBRARY_PATH="$DIR/lib:$LD_LIBRARY_PATH"
exec "$DIR/davmp3" "$@" 2>>"$DIR/davmp3.stderr.log"
