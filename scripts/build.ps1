# Builds `out\reverie.exe` (the settings) and `out\reverie.scr` (the screen saver). They are the same program.
# -Test also runs all tests.
param([switch]$Test)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "use_build_tools.ps1")
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$outputFolder = Join-Path $repositoryRoot "out"
$program = Join-Path $outputFolder "reverie.exe"
$screenSaver = Join-Path $outputFolder "reverie.scr"

Push-Location $repositoryRoot
try {
    & (Join-Path $PSScriptRoot "build_shaders.ps1")
    New-Item -ItemType Directory -Force $outputFolder | Out-Null
    & blood.exe pkg fetch
    if ($LASTEXITCODE -ne 0) { throw "Blood cannot get its packages." }
    if ($Test) {
        & blood.exe test
        if ($LASTEXITCODE -ne 0) { throw "A Blood test failed." }
        $check = Join-Path $outputFolder "shim_check.exe"
        & clang.exe -std=c23 -Wall -Wextra -Werror -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUNICODE -D_UNICODE -DCOBJMACROS `
            shim\tests\shim_check.c -o $check -ld3d11 -ldxgi -ldxguid -luser32 -lgdi32 -ladvapi32 -lcomctl32
        if ($LASTEXITCODE -ne 0) { throw "The shim test does not compile." }
        & $check (Join-Path $outputFolder "pictures")
        if ($LASTEXITCODE -ne 0) { throw "A shim test failed." }
    }
    & blood.exe build reverie.main -o $program
    if ($LASTEXITCODE -ne 0) { throw "Blood cannot build Reverie. If it is open, close it and try again." }
    Copy-Item -LiteralPath $program -Destination $screenSaver -Force
    Write-Host "Built $program and $screenSaver"
} finally { Pop-Location }
