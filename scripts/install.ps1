# Installs the build of `out` for this Windows user and adds Reverie to the Start menu.
# Run it again after each build to update the installed program.
$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$installFolder = Join-Path $env:LOCALAPPDATA "Programs\Reverie"
$sources = "out\reverie.exe", "out\reverie.scr", "assets\reverie.ico" | ForEach-Object { Join-Path $repositoryRoot $_ }
foreach ($source in $sources) { if (-not (Test-Path -LiteralPath $source)) { throw "$source is missing. Run scripts\build.ps1 first." } }

$installedPaths = "reverie.exe", "reverie.scr" | ForEach-Object { Join-Path $installFolder $_ }
if (Get-Process | Where-Object { $_.Path -in $installedPaths }) { throw "Reverie is open. Close it and try again." }
New-Item -ItemType Directory -Force $installFolder | Out-Null
Copy-Item -LiteralPath $sources -Destination $installFolder -Force

$shortcutPath = Join-Path ([Environment]::GetFolderPath("Programs")) "Reverie.lnk"
$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcutPath)
$shortcut.TargetPath = Join-Path $installFolder "reverie.exe"
$shortcut.WorkingDirectory = $installFolder
$shortcut.IconLocation = Join-Path $installFolder "reverie.ico"
$shortcut.Description = "Reverie screen saver settings"
$shortcut.Save()

# If the screen saver is the copy in `out`, use the installed copy.
$desktopKey = "HKCU:\Control Panel\Desktop"
$activeScreenSaver = (Get-ItemProperty $desktopKey)."SCRNSAVE.EXE"
if ($activeScreenSaver -eq (Join-Path $repositoryRoot "out\reverie.scr")) {
    $installedScreenSaver = Join-Path $installFolder "reverie.scr"
    # Windows does not start a screen saver that has a space in its path. The switch in the settings can use a short path.
    if ($installedScreenSaver.Contains(" ")) { Write-Warning "Open Reverie and set 'use reverie as the screen saver' to on." }
    else { Set-ItemProperty $desktopKey -Name "SCRNSAVE.EXE" -Value $installedScreenSaver }
}
Write-Host "Installed in $installFolder. Start menu: Reverie"
