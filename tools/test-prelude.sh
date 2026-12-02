#!/usr/bin/env bash
# Build plisp-capi from PLISP_SRC and run tests/prelude_test.c against it (Linux or macOS; no Unreal needed).
#   PLISP_SRC=<p'lisp checkout> tools/test-prelude.sh [actors]
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
src="${PLISP_SRC:?set PLISP_SRC to a plisp checkout}"
n="${1:-1000}"
(cd "$src" && cargo build --release -p plisp-capi)
out="$(mktemp -d)"
cc -O2 -DN="$n" -I"$src/plisp-embed/include" -I"$src/plisp-capi/include" "$here/tests/prelude_test.c" \
  -L"$src/target/release" -lplisp_capi -lm -Wl,-rpath,"$src/target/release" -o "$out/prelude_test"
cd "$out"
( while [ ! -s port ]; do sleep 0.2; done
  python3 "$here/tools/nrepl-eval.py" '(def radius 450.0)' "$(cat port)" demo.orbiter ) &
"$out/prelude_test" "$here"
wait
cc -O2 -I"$src/plisp-embed/include" "$here/tests/scene_test.c" \
  -L"$src/target/release" -lplisp_capi -lm -Wl,-rpath,"$src/target/release" -o "$out/scene_test"
"$out/scene_test" "$here"
cc -O2 -I"$src/plisp-embed/include" "$here/tests/exports_test.c" \
  -L"$src/target/release" -lplisp_capi -lm -Wl,-rpath,"$src/target/release" -o "$out/exports_test"
"$out/exports_test" "$here"
