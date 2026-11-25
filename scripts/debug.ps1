$ErrorActionPreference = "Stop"

& "$PSScriptRoot\scripts\build.ps1" "Debug"

New-Item -ItemType Directory -Force -Path "runtest" | Out-Null
Push-Location runtest
$env:VKLR_TRACE = "1"
$env:VKLR_CONTENT = (Resolve-Path "..").Path
try {
    # No lldb equivalent here (that's macOS-only in debug.sh); attach your
    # debugger of choice (e.g. Visual Studio, WinDbg) to the launched process,
    # or run it under one directly, e.g.:
    #   devenv /debugexe ..\build\Debug\src\program.exe
    & "..\build\Debug\src\program.exe"
} finally {
    Remove-Item Env:VKLR_TRACE -ErrorAction SilentlyContinue
    Remove-Item Env:VKLR_CONTENT -ErrorAction SilentlyContinue
    Pop-Location
}
