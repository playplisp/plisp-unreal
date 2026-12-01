#!/usr/bin/env bash
# Build the editor target and run the PLisp automation tests with no window (macOS; UE_ROOT defaults to 5.8).
#   tools/run-editor-tests.sh [test filter, default PLisp]
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
ue="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
filter="${1:-PLisp}"
"$ue/Engine/Build/BatchFiles/Mac/Build.sh" PlispTracerEditor Mac Development \
  -Project="$here/PlispTracer.uproject" -NoHotReloadFromIDE -WaitMutex
log="$here/Saved/Logs/editor-tests.log"
mkdir -p "$(dirname "$log")"
"$ue/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$here/PlispTracer.uproject" \
  -ExecCmds="Automation RunTests $filter;Quit" -TestExit="Automation Test Queue Empty" \
  -unattended -nullrhi -nosplash -nosound -stdout -FullStdOutLogOutput -abslog="$log" || true
grep -E "Test Completed|Result=|LogAutomationController: (Error|Warning|Display): " "$log" | grep -v "^$" | tail -60
grep -q "Result={Success}" "$log" && ! grep -q "Result={Fail" "$log"
