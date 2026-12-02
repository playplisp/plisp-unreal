#!/usr/bin/env bash
# Build the editor target and run the PLisp automation tests with no window (macOS or Linux; UE_ROOT defaults to
# 5.8 in Epic's install folder on a Mac, ~/UnrealEngine on Linux).
#   tools/run-editor-tests.sh [test filter, default PLisp]
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
filter="${1:-PLisp}"
if [ "$(uname)" = Darwin ]; then
  ue="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"; plat=Mac
  editor="$ue/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
else
  ue="${UE_ROOT:-$HOME/UnrealEngine}"; plat=Linux
  editor="$ue/Engine/Binaries/Linux/UnrealEditor"
fi
"$ue/Engine/Build/BatchFiles/$plat/Build.sh" PlispTracerEditor "$plat" Development \
  -Project="$here/PlispTracer.uproject" -NoHotReloadFromIDE -WaitMutex
log="$here/Saved/Logs/editor-tests.log"
mkdir -p "$(dirname "$log")"
"$editor" "$here/PlispTracer.uproject" \
  -ExecCmds="Automation RunTests $filter;Quit" -TestExit="Automation Test Queue Empty" \
  -unattended -nullrhi -nosplash -nosound -stdout -FullStdOutLogOutput -abslog="$log" || true
grep -E "Test Completed|Result=|LogAutomationController: (Error|Warning|Display): " "$log" | grep -v "^$" | tail -60
grep -q "Result={Success}" "$log" && ! grep -q "Result={Fail" "$log"
