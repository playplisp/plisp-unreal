#!/usr/bin/env bash
# Package the plugin for Fab: source plus the prebuilt p'lisp library for every platform, no Binaries/ or
# Intermediate/ (Fab compiles the C++ modules itself, once per engine version you select).
#   tools/make-fab-zip.sh <version> <libs dir>
# <libs dir> holds Win64/plisp_capi.dll and plisp_capi.dll.lib, Mac/libplisp_capi.dylib and Linux/libplisp_capi.so,
# the same layout tools/build-plisp-capi.sh writes under Plugins/PLisp/Binaries/ThirdParty/PLispLib.
# Set FAB_URL to the listing's com.epicgames.launcher:// link once Fab has made the listing.
# Writes dist/plisp-unreal-fab-<version>.zip.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
version="${1:?version, for example 0.2.0}"
libs="$(cd "${2:?libs dir}" && pwd)"
for f in Win64/plisp_capi.dll Win64/plisp_capi.dll.lib Mac/libplisp_capi.dylib Linux/libplisp_capi.so; do
  [ -f "$libs/$f" ] || { echo "missing $libs/$f" >&2; exit 1; }
done
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
p="$stage/PLisp"
mkdir -p "$p"
cp -r "$here/Plugins/PLisp/Source" "$here/Plugins/PLisp/Resources" "$here/Plugins/PLisp/Config" "$p/"
cp "$here/LICENSE" "$here/THIRD-PARTY-NOTICES.md" "$p/"
# Fab buyers get the runtime and the editor REPL; the tests drive the demo project, which is not in the plugin.
rm -rf "$p/Source/PLispTests" "$p/Source/PLispLib/lib"
mkdir -p "$p/Source/PLispLib/lib"
cp -r "$libs/Win64" "$libs/Mac" "$libs/Linux" "$p/Source/PLispLib/lib/"
strip --strip-debug "$p/Source/PLispLib/lib/Linux/libplisp_capi.so" 2>/dev/null || true
python3 - "$here/Plugins/PLisp/PLisp.uplugin" "$p/PLisp.uplugin" "$version" "${FAB_URL:-}" <<'PY'
import json, sys
src, dst, version, fab = sys.argv[1:]
u = json.load(open(src))
u["VersionName"] = version
u["Modules"] = [m for m in u["Modules"] if m["Name"] != "PLispTests"]
u["DocsURL"] = "https://github.com/playplisp/plisp-unreal#readme"
u["SupportURL"] = "https://github.com/playplisp/plisp-unreal/issues"
if fab:
    u["FabURL"] = fab
json.dump(u, open(dst, "w"), indent="\t")
PY
mkdir -p "$here/dist"
out="$here/dist/plisp-unreal-fab-$version.zip"
rm -f "$out"
(cd "$stage" && zip -qr "$out" PLisp)
echo "$out"
unzip -l "$out" | tail -1
