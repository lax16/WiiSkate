#!/usr/bin/env bash
# Builds the recorder for Linux (glibc) and Windows into prebuilt/, on Linux. Needs clang, LLVM-MinGW
# (https://github.com/mstorsjo/llvm-mingw, folder in MINGW) and the Rust target:
#   rustup target add x86_64-pc-windows-gnullvm
# To build it only for yourself: cargo build --release
set -euo pipefail
cd "$(dirname "$0")"
repo=$(cd .. && pwd)
: "${MINGW:?set MINGW to the LLVM-MinGW folder}"
target=${CARGO_TARGET_DIR:-$PWD/target}
# No local paths in the programs.
paths="--remap-path-prefix=${CARGO_HOME:-$HOME/.cargo}=/cargo --remap-path-prefix=$target=/target --remap-path-prefix=$repo=/src"
export CARGO_TARGET_X86_64_PC_WINDOWS_GNULLVM_LINKER=$MINGW/bin/x86_64-w64-mingw32-clang
export CC_x86_64_pc_windows_gnullvm=$MINGW/bin/x86_64-w64-mingw32-clang AR_x86_64_pc_windows_gnullvm=$MINGW/bin/llvm-ar
export CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_RUSTFLAGS="$paths"
export CARGO_TARGET_X86_64_PC_WINDOWS_GNULLVM_RUSTFLAGS="$paths -C target-feature=+crt-static"
cargo build --release --locked --target x86_64-unknown-linux-gnu --target x86_64-pc-windows-gnullvm
mkdir -p "$repo/prebuilt"
cp "$target/x86_64-unknown-linux-gnu/release/wiiskate-recorder" "$repo/prebuilt/wiiskate-recorder-linux"
cp "$target/x86_64-pc-windows-gnullvm/release/wiiskate-recorder.exe" "$repo/prebuilt/wiiskate-recorder.exe"
