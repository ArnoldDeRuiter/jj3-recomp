#!/usr/bin/env bash
# Compile gen/ and runtime/ for one target, with its own tools if they are here, otherwise in a container.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
usage() {
  echo "usage: recompile.sh ubuntu|raspberrypi|switch|webos|wasm|windows|macos [cmake options]" >&2
  echo "  TESTS=1        also build and run the unit tests" >&2
  echo "  WITH_GAME=DIR  put your copy of the game in the package too; never share that one" >&2
  exit 2
}
die() { echo "recompile: $*" >&2; exit 1; }
target=${1:-}; [ $# -eq 0 ] || shift
gen=${GEN_DIR:?set GEN_DIR to a gen-ID folder, as the Makefile does}; toolkit=${PCRECOMP_DIR:-$root/third_party/pcrecomp}; out=${BUILD_DIR:-$root/build/$target}
host=$(uname -s)/$(uname -m)
case $target in
  ubuntu) here=1; need="sudo apt install cmake gcc libsdl2-dev" ;;
  raspberrypi) need="sudo apt install cmake gcc libsdl2-dev"; case $host in Linux/aarch64) here=1 ;; *) here= ;; esac ;;
  macos) need="brew install cmake sdl2"; case $host in Darwin/*) here=1 ;; *) here= ;; esac ;;
  windows) need="MSYS2 with mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2}"; case $host in MINGW*|MSYS*) here=1 ;; *) here= ;; esac ;;
  switch) need="devkitPro with switch-dev and switch-sdl2"; here=${DEVKITPRO:-} ;;
  wasm) need="the Emscripten SDK"; here=${EMSDK:-} ;;
  webos) need="the webosbrew toolchain in WEBOS_SDK"; here=${WEBOS_SDK:-} ;;
  *) usage ;;
esac
source=$root/runtime
[ -f "$gen/include/program.h" ] || die "no lifted code in $gen; run scripts/decompile.sh GAME_DIR first"
with_game=${WITH_GAME:+$(cd "$WITH_GAME" && pwd)}
mkdir -p "$out"; gen=$(cd "$gen" && pwd); toolkit=$(cd "$toolkit" && pwd); out=$(cd "$out" && pwd)

if [ -z "$here" ] && [ -z "${JAZZ_CONTAINER:-}" ]; then
  command -v docker >/dev/null || die "$target needs $need, or Docker"
  image=jazz-build-$target
  echo "recompile: preparing the $target tools (the first time downloads them)"
  docker build -q --target "$target" -t "$image" - <"$root/cmake/targets/Dockerfile" >/dev/null || die "cannot build the $target container"
  mounts=(-v "$root:/repo:ro" -v "$gen:/gen:ro" -v "$toolkit:/toolkit:ro" -v "$out:/out")
  [ -z "$with_game" ] || mounts+=(-v "$with_game:/game:ro" -e WITH_GAME=/game)
  exec docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp -e JAZZ_CONTAINER=1 -e TESTS="${TESTS:-}" \
    -e GEN_DIR=/gen -e PCRECOMP_DIR=/toolkit -e BUILD_DIR=/out "${mounts[@]}" \
    "$image" bash /repo/scripts/recompile.sh "$target" "$@"
fi

command -v cmake >/dev/null || die "cmake is missing; $target needs: $need"
cmake -S "$source" -B "$out" -DCMAKE_TOOLCHAIN_FILE="$root/cmake/targets/$target.cmake" -DGEN_DIR="$gen" -DPCRECOMP_DIR="$toolkit" "$@" >"$out/configure.log" 2>&1 \
  || { tail -n 20 "$out/configure.log" >&2; die "cmake failed; $target needs: $need"; }
jobs=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
cmake --build "$out" -j "$jobs"
if [ -n "${TESTS:-}" ]; then cmake --build "$out" -j "$jobs" --target tests; (cd "$out" && ctest --output-on-failure); fi
if [ "$target" != ubuntu ] && [ "$target" != wasm ]; then python3 "$root/tools/package.py" "$target" "$out" ${with_game:+"$with_game"}; fi
