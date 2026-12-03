#!/usr/bin/env bash
# Build the p'lisp C library (plisp-capi) and put it where the plugin's PLispLib module looks.
#   PLISP_SRC=<checkout of playplisp/plisp> tools/build-plisp-capi.sh [mac|win64|linux]
# mac: a universal (arm64 + x86_64) dylib, on a Mac. win64: cross-built on Linux with cargo-xwin. linux: x86_64, on Linux.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
src="${PLISP_SRC:?set PLISP_SRC to a plisp checkout}"
target="${1:-mac}"
out="$here/Plugins/PLisp/Binaries/ThirdParty/PLispLib"
inc="$here/Plugins/PLisp/Source/PLispLib/include"
cp "$src/plisp-embed/include/plisp.h" "$src/plisp-capi/include/plisp_nrepl.h" "$inc/"
case "$target" in
  mac)
    rustup target add aarch64-apple-darwin x86_64-apple-darwin >/dev/null
    for t in aarch64-apple-darwin x86_64-apple-darwin; do
      (cd "$src" && cargo build --release -p plisp-capi --target "$t")
    done
    mkdir -p "$out/Mac"
    lipo -create -output "$out/Mac/libplisp_capi.dylib" \
      "$src/target/aarch64-apple-darwin/release/libplisp_capi.dylib" \
      "$src/target/x86_64-apple-darwin/release/libplisp_capi.dylib"
    install_name_tool -id @rpath/libplisp_capi.dylib "$out/Mac/libplisp_capi.dylib"
    ;;
  win64)
    rustup target add x86_64-pc-windows-msvc >/dev/null
    (cd "$src" && cargo xwin build --release -p plisp-capi --target x86_64-pc-windows-msvc)
    mkdir -p "$out/Win64"
    cp "$src/target/x86_64-pc-windows-msvc/release/plisp_capi.dll" \
       "$src/target/x86_64-pc-windows-msvc/release/plisp_capi.dll.lib" "$out/Win64/"
    ;;
  linux)
    # The SONAME lets PLispRuntime's link to libplisp_capi.so resolve to the copy PLispLoader opened (no rpath needed).
    (cd "$src" && cargo rustc --release -p plisp-capi --target x86_64-unknown-linux-gnu --crate-type cdylib \
      -- -C link-arg=-Wl,-soname,libplisp_capi.so)
    mkdir -p "$out/Linux"
    cp "$src/target/x86_64-unknown-linux-gnu/release/libplisp_capi.so" "$out/Linux/"
    ;;
  *) echo "usage: $0 [mac|win64|linux]" >&2; exit 2 ;;
esac
ls -l "$out"/*
