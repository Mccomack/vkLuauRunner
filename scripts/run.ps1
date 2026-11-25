$ErrorActionPreference = "Stop"

& "$PSScriptRoot\scripts\build.ps1" "Release"

New-Item -ItemType Directory -Force -Path "runtest" | Out-Null
Push-Location runtest
$env:VKLR_CONTENT = (Resolve-Path "..").Path
try {
    & "..\build\Release\src\program.exe"
} finally {
    Remove-Item Env:VKLR_CONTENT -ErrorAction SilentlyContinue
    Pop-Location
}
