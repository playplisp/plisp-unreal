# Build the editor target and run the PLisp automation tests with no window (Windows; UE_ROOT defaults to
# F:\Epic Games\UE_5.8, then C:\Program Files\Epic Games\UE_5.8).
#   powershell -ExecutionPolicy Bypass -File tools\run-editor-tests.ps1 [-Filter PLisp]
param([string]$Filter = "PLisp")
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $PSScriptRoot
$ue = $env:UE_ROOT
if (-not $ue) {
  foreach ($c in @("F:\Epic Games\UE_5.8", "C:\Program Files\Epic Games\UE_5.8")) { if (Test-Path $c) { $ue = $c; break } }
}
if (-not $ue) { throw "Set UE_ROOT to the Unreal Engine 5.8 folder" }
$project = Join-Path $here "PlispTracer.uproject"
& "$ue\Engine\Build\BatchFiles\Build.bat" PlispTracerEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
if ($LASTEXITCODE -ne 0) { throw "build failed" }
$log = Join-Path $here "Saved\Logs\editor-tests.log"
New-Item -ItemType Directory -Force -Path (Split-Path $log) | Out-Null
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project "-ExecCmds=Automation RunTests $Filter;Quit" `
  "-TestExit=Automation Test Queue Empty" -unattended -nullrhi -nosplash -nosound -stdout -FullStdOutLogOutput "-abslog=$log"
Select-String -Path $log -Pattern "Test Completed|Result=|LogAutomationController: (Error|Warning|Display): " | Select-Object -Last 60 | ForEach-Object { $_.Line }
$text = Get-Content $log -Raw
if ($text -match "Result=\{Success\}" -and $text -notmatch "Result=\{Fail") { exit 0 } else { exit 1 }
