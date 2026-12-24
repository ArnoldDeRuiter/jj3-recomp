#!/usr/bin/env bash
# Usage: make.sh. Compiles the stand-in into work/stand-in/System/ and lifts it into gen-stand-in/. Needs i686-w64-mingw32-gcc, or Docker.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd); here=$root/tests/stand-in
game=$root/work/stand-in; mkdir -p "$game/System"
if ! command -v i686-w64-mingw32-gcc >/dev/null && [ -z "${JAZZ_CONTAINER:-}" ]; then
  docker build -q -t jazz-stand-in-jj3 - <"$here/Dockerfile" >/dev/null
  docker run --rm --network none --user "$(id -u):$(id -g)" -e JAZZ_CONTAINER=1 -v "$root:$root" jazz-stand-in-jj3 bash "$here/make.sh"
else
  # The processor of the time, no library of the compiler's, and the same bytes from every run.
  gcc="i686-w64-mingw32-gcc -std=gnu11 -Wall -Wextra -Werror -march=pentium-mmx -mfpmath=387 -O2 -fno-tree-loop-distribute-patterns -fno-ident -nostdlib -Wl,--no-insert-timestamp,-s"
  $gcc -shared -o "$game/System/SoftDrv.dll" "$here/library.c" -Wl,--entry=_start_library@12,--image-base=0x10100000,--dynamicbase,--out-implib="$game/library.a" -lkernel32
  $gcc -o "$game/System/stand-in.exe" "$here/program.c" "$game/library.a" -Wl,--entry=_start,--subsystem=windows,--image-base=0x10900000,--disable-dynamicbase -lgdi32 -lwinmm -luser32 -lkernel32
fi
[ -z "${JAZZ_CONTAINER:-}" ] || exit 0
venv=${JAZZ_VENV:-$root/work/venv}
[ -x "$venv/bin/python" ] || { python3 -m venv "$venv"; "$venv/bin/python" -m pip install -q -r "$root/tools/requirements.txt"; }
rm -rf "$root/gen-stand-in"
"$venv/bin/python" "$root/tools/lift.py" --pcrecomp "${PCRECOMP_DIR:-$root/third_party/pcrecomp}" --stand-in "$game/System" "$root/gen-stand-in"
