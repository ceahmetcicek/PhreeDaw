# Installs a Release build under %LOCALAPPDATA%\Programs and points a Desktop
# shortcut at it. A process started from the Desktop can run with a lowered
# token and fail to save; started from Programs it runs at the user's own level.
param([Parameter(Mandatory = $true)][string]$From)

$ErrorActionPreference = "Stop"

$to = Join-Path $env:LOCALAPPDATA "Programs\PhreeDaw"
$exe = "PhreeDaw M3.exe"
$lnk = Join-Path ([Environment]::GetFolderPath("Desktop")) "PhreeDaw.lnk"

if (-not (Test-Path (Join-Path $From $exe))) {
    Write-Output "no build in $From"
    exit 1
}

New-Item -ItemType Directory -Force -Path $to | Out-Null

# Copy instead of mirroring: nothing in the install folder is ever deleted, and
# robocopy skips files that are already identical.
$copy = Start-Process -FilePath robocopy `
    -ArgumentList @("`"$From`"", "`"$to`"", "/E", "/NFL", "/NDL", "/NJH", "/NJS", "/NP") `
    -Wait -PassThru -NoNewWindow
if ($copy.ExitCode -ge 8) {
    throw "robocopy failed with exit code $($copy.ExitCode)"
}

$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($lnk)
$shortcut.TargetPath = Join-Path $to $exe
$shortcut.WorkingDirectory = $to
$shortcut.IconLocation = (Join-Path $to $exe) + ",0"
$shortcut.Save()

Write-Output ("installed " + (Join-Path $to $exe))
Write-Output ("shortcut " + $lnk)
exit 0
