# Sets the environment of the Visual Studio Build Tools. Without it, Blood cannot compile the C files.
$ErrorActionPreference = "Stop"
$locator = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$visualStudio = if (Test-Path -LiteralPath $locator) {
    & $locator -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
}
if (-not $visualStudio) { throw "Install the Visual Studio Build Tools with 'Desktop development with C++'." }
$environmentScript = Join-Path $visualStudio "VC\Auxiliary\Build\vcvars64.bat"
cmd.exe /d /s /c "`"$environmentScript`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -LiteralPath "Env:$($Matches[1])" -Value $Matches[2] }
}
