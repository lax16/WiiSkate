#!/usr/bin/env bash
# Compiles the patch into prebuilt/sd. Needs python3, clang and ld.lld (LLVM with the PowerPC target).
# Extra arguments go to patch/build.py. OUT=<dir>: another output folder.
set -euo pipefail
root=$(cd "$(dirname "$0")" && pwd)
sd=${OUT:-$root/prebuilt/sd}
objects=$(mktemp -d)
trap 'rm -rf "$objects"' EXIT
python3 "$root/patch/build.py" "$objects" "$@"
mkdir -p "$sd/riivolution" "$sd/wiiskate"
cp "$objects/loader.bin" "$objects/skate.bin" "$sd/wiiskate/"
sed "s/@CALL@/$(cat "$objects/call.txt")/" "$root/patch/wiiskate.xml" > "$sd/riivolution/wiiskate.xml"
echo "built $sd"
