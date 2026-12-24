#!/usr/bin/env bash
# Fetch pcrecomp at the pinned commit; scripts/decompile.sh does this too, but needs a game.
set -euo pipefail
cd "$(dirname "$0")/.."
read -r url commit <versions/pcrecomp.pin
git init -q third_party/pcrecomp
git -C third_party/pcrecomp fetch -q --depth 1 "$url" "$commit"
git -C third_party/pcrecomp checkout -q --detach "$commit"
