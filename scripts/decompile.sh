#!/usr/bin/env bash
# Turn your own copy of Jazz Jackrabbit 3 into platform-neutral C in gen-jj3/. Usage: decompile.sh GAME_DIR
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)

die() { echo "decompile: $*" >&2; exit 1; }
sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }

[ $# -eq 1 ] || { sed -n 2p "$0" >&2; exit 2; }
[ -d "$1/System" ] || die "no System folder in $1: give the folder of the game, with Maps, Music, System and Textures in it"
game=$(cd "$1" && pwd)
py=$(command -v python3 || command -v python) || die "Python 3.8 or newer is required"
gen=${GEN_DIR:-$root/gen-jj3}

# 1. Verify: every program file must be the one this was made for; data may differ (the unofficial patch's settings, saves).
missing=0 changed=0 programs=0
while read -r want name; do
  case $name in *.exe|*.dll|*.EXE|*.DLL) program=1 ;; *) program= ;; esac
  if [ ! -f "$game/$name" ]; then
    [ -z "$program" ] || die "missing $name"
    echo "missing  $name" >&2; missing=$((missing + 1))
  elif [ "$(sha256 "$game/$name")" != "$want" ]; then
    [ -z "$program" ] || die "$name is not the version this supports (sha256 $want)"
    echo "modified $name" >&2; changed=$((changed + 1))
  else
    programs=$((programs + ${program:-0}))
  fi
done <"$root/versions/jj3.sha256"
echo "verified $programs program files: Jazz Jackrabbit 3 with the unofficial patch 1.3c"
[ "$missing" -eq 0 ] || echo "warning: $missing data files are missing" >&2
[ "$changed" -eq 0 ] || echo "warning: $changed data files differ from the reference copy" >&2

# 2. Toolkit: pcrecomp at the pinned commit, or the checkout in PCRECOMP_DIR.
read -r url commit <"$root/versions/pcrecomp.pin"
toolkit=${PCRECOMP_DIR:-$root/third_party/pcrecomp}
if [ -z "${PCRECOMP_DIR:-}" ]; then
  if [ ! -d "$toolkit/.git" ]; then
    git init -q "$toolkit"
    git -C "$toolkit" remote add origin "$url"
  fi
  if [ "$(git -C "$toolkit" rev-parse -q --verify HEAD || true)" != "$commit" ]; then
    git -C "$toolkit" fetch -q --depth 1 origin "$commit" || die "cannot fetch pcrecomp $commit"
    git -C "$toolkit" checkout -q --detach "$commit"
  fi
fi

# 3. The modules to C, with Capstone and pefile at the pinned versions in a Python of its own.
venv=${JAZZ_VENV:-$root/work/venv}
pinned=$("$venv/bin/python" -m pip freeze 2>/dev/null | grep -cxF -f "$root/tools/requirements.txt" || true)
if [ "$pinned" != "$(grep -c . "$root/tools/requirements.txt")" ]; then
  echo "decompile: preparing Python packages in $venv (the first time downloads them)"
  "$py" -m venv "$venv" || die "cannot make a Python environment; Ubuntu needs: sudo apt install python3-venv"
  "$venv/bin/python" -m pip install -q -r "$root/tools/requirements.txt" || die "cannot install $(tr '\n' ' ' <"$root/tools/requirements.txt")"
fi
rm -rf "$gen"
"$venv/bin/python" "$root/tools/lift.py" --pcrecomp "$toolkit" "$game/System" "$gen"
echo "lifted to $gen: $(find "$gen/src" -name '*.c' | wc -l | tr -d ' ') C files. Keep this folder to yourself: it is derived from the game."
