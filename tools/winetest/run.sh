#!/usr/bin/env bash
# Run the original in Wine and take the screen at given seconds. Usage: run.sh GAME_DIR OUT_DIR "GAME ARGS" SECONDS...   PROGRAM and FORMAT: another program than the game, another kind of picture than png.
set -euo pipefail
[ $# -ge 4 ] || { sed -n 2p "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
game=$(cd "$1" && pwd); mkdir -p "$2"; out=$(cd "$2" && pwd); args=$3; shift 3
docker image inspect jazz-winetest-jj3 >/dev/null 2>&1 || docker build -t jazz-winetest-jj3 - <"$here/Dockerfile"
# Unreal times itself with rdtsc, so this run is on the real clock: compare scenes that hold still, not moments.
docker run --rm --init --network none -v "$game:/ro:ro" -v "$out:/out" -e ARGS="$args" -e PROGRAM="${PROGRAM:-Jazz3d.exe}" -e FORMAT="${FORMAT:-png}" -e SECONDS_AT="$*" \
  -e OWNER="$(id -u):$(id -g)" jazz-winetest-jj3 bash -c '
    cp -r /ro /game; chmod -R u+w /game; rm -f /game/System/Running.ini
    export WINEDEBUG=-all WINEPREFIX=/prefix WINEARCH=win32 DISPLAY=:9
    Xvfb :9 -screen 0 1920x1200x24 >/dev/null 2>&1 & sleep 1
    wineboot -i >/out/wine.log 2>&1
    # no Direct3D: the game falls back to its software renderer, as the recompiled one does
    wine reg add "HKCU\\Software\\Wine\\Direct3D" /v renderer /d no3d /f >>/out/wine.log 2>&1; wineserver -w
    cd /game/System; wine "$PROGRAM" $ARGS >>/out/wine.log 2>&1 & start=$(date +%s)
    for s in $SECONDS_AT; do
      while [ $(( $(date +%s) - start )) -lt "$s" ]; do sleep 0.2; done
      import -window root -depth 8 "/out/wine$(printf %03d "$s").$FORMAT"
    done
    wineserver -k; cp /game/System/JAZZ3D.log /out/ 2>/dev/null || true
    chown -R "$OWNER" /out'
