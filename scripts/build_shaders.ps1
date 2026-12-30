# Compiles the shaders of `shaders/animations.hlsl` into `shim/shaders_dxbc.inc`.
$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$source = Join-Path $repositoryRoot "shaders\animations.hlsl"
$output = Join-Path $repositoryRoot "shim\shaders_dxbc.inc"
$compiler = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\fxc.exe" -ErrorAction SilentlyContinue | Select-Object -Last 1
if (-not $compiler) { throw "fxc.exe is not installed. Install a Windows 10 or 11 SDK." }

$workFolder = Join-Path ([IO.Path]::GetTempPath()) ("reverie-shaders-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $workFolder | Out-Null
try {
    $functionNames = [regex]::Matches([IO.File]::ReadAllText($source), "(?m)^float4 (\w+)\(.*\) : SV_(Position|Target) \{") 
    $text = New-Object Text.StringBuilder
    [void]$text.Append("// scripts/build_shaders.ps1 made this file from shaders/animations.hlsl. Do not change it.`n")
    foreach ($function in $functionNames) {
        $name = $function.Groups[1].Value
        $profile = if ($function.Groups[2].Value -eq "Position") { "vs_5_0" } else { "ps_5_0" }
        $header = Join-Path $workFolder "$name.h"
        & $compiler.FullName /nologo /O3 /WX /Qstrip_reflect /Qstrip_debug /T $profile /E $name /Vn "${name}_code" /Fh $header $source | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "The shader '$name' does not compile. Read the messages above." }
        # The header starts with a listing of the instructions. Only the bytes are necessary.
        $content = [IO.File]::ReadAllText($header).Replace("`r`n", "`n")
        [void]$text.Append("static " + $content.Substring($content.IndexOf("const BYTE")).Trim() + "`n")
    }
    [IO.File]::WriteAllText($output, $text.ToString(), (New-Object Text.UTF8Encoding $false))
    Write-Host "$($functionNames.Count) shaders: $output"
} finally { Remove-Item -Recurse -Force $workFolder }
