# Removes what install.ps1 put in place: the program files, the two shortcuts
# and the Settings > Apps entry. Projects, settings and the User Library in
# Documents and %APPDATA% stay; so does anything else in the install folder.
$ErrorActionPreference = "Continue"

$to = Join-Path $env:LOCALAPPDATA "Programs\PhreeDaw"

Get-Process -Name "PhreeDaw M3" -ErrorAction SilentlyContinue | ForEach-Object {
    $_.CloseMainWindow() | Out-Null
    $_.WaitForExit(15000) | Out-Null
}

foreach ($file in @("PhreeDaw M3.exe", "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll", "version.txt")) {
    Remove-Item -LiteralPath (Join-Path $to $file) -Force -ErrorAction SilentlyContinue
}

foreach ($lnk in @(
    (Join-Path ([Environment]::GetFolderPath("Programs")) "PhreeDaw.lnk"),
    (Join-Path ([Environment]::GetFolderPath("Desktop")) "PhreeDaw.lnk"))) {
    Remove-Item -LiteralPath $lnk -Force -ErrorAction SilentlyContinue
}

Remove-Item -Path "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\PhreeDaw" -Recurse -Force -ErrorAction SilentlyContinue

# The .phd association, only if it is still ours.
$phd = "HKCU:\Software\Classes\.phd"
if ((Get-ItemProperty -Path $phd -ErrorAction SilentlyContinue).'(default)' -eq "PhreeDaw.Project") {
    Remove-Item -Path $phd -Recurse -Force -ErrorAction SilentlyContinue
}
Remove-Item -Path "HKCU:\Software\Classes\PhreeDaw.Project" -Recurse -Force -ErrorAction SilentlyContinue

# This script is the last file: remove it, and the folder if nothing else is left.
$self = Join-Path $to "uninstall.ps1"
Start-Process -WindowStyle Hidden -FilePath cmd.exe -ArgumentList "/c timeout /t 2 >nul & del `"$self`" & rmdir `"$to`" 2>nul"
