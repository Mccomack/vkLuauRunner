$ErrorActionPreference = "Stop"

& "$PSScriptRoot\build.ps1" "Release"

New-Item -ItemType Directory -Force -Path "runtest" | Out-Null
Push-Location runtest
$env:VKLR_CONTENT = (Resolve-Path "..").Path
try {
    & "..\build\Release\program.exe"
} finally {
    Remove-Item Env:VKLR_CONTENT -ErrorAction SilentlyContinue
    Pop-Location
}
