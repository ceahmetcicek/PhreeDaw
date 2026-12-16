# Builds PhreeDaw-<version>-Setup.exe from a Release build: installer/setup.cpp
# with the exe, the MSVC runtime DLLs (app-local, so it runs on a PC without
# the VC++ redistributable) and installer/install.ps1 embedded as resources.
# Needs Visual Studio's C++ tools; no installer toolkit and no admin rights.
#
#   powershell -ExecutionPolicy Bypass -File scripts\make-installer.ps1 [-Build build] [-Out <folder>]
param(
    [string]$Build = (Join-Path $PSScriptRoot "..\build"),
    [string]$Out = (Join-Path $env:USERPROFILE "Downloads")
)

$ErrorActionPreference = "Stop"

$root = Resolve-Path (Join-Path $PSScriptRoot "..")
$exe = Join-Path $Build "apps\m3\phree_m3_artefacts\Release\PhreeDaw M3.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "no Release build at $exe" }

# The version is the CMake project version.
$cmake = Get-Content (Join-Path $root "CMakeLists.txt") -Raw
if ($cmake -notmatch 'project\(PhreeDaw VERSION ([0-9.]+)') { throw "no project version in CMakeLists.txt" }
$version = $Matches[1]

$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"

# The newest MSVC runtime that Visual Studio ships for redistribution.
$crt = Get-ChildItem -Path (Join-Path $vs "VC\Redist\MSVC") -Directory |
    Sort-Object Name -Descending |
    ForEach-Object { Get-ChildItem -Path (Join-Path $_.FullName "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue } |
    Select-Object -First 1
if ($null -eq $crt) { throw "no MSVC redistributable runtime found under $vs" }

$stage = Join-Path (Get-Item -LiteralPath $env:TEMP).FullName "PhreeDaw-setup-stage"
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $stage | Out-Null

Set-Content -LiteralPath (Join-Path $stage "version.txt") -Value $version -Encoding ascii

# Resource ids 101.. in the order setup.cpp lists the files.
$payload = @(
    @{ Name = "PhreeDawM3.exe";     From = $exe },
    @{ Name = "msvcp140.dll";       From = Join-Path $crt.FullName "msvcp140.dll" },
    @{ Name = "vcruntime140.dll";   From = Join-Path $crt.FullName "vcruntime140.dll" },
    @{ Name = "vcruntime140_1.dll"; From = Join-Path $crt.FullName "vcruntime140_1.dll" },
    @{ Name = "install.ps1";        From = Join-Path $PSScriptRoot "installer\install.ps1" },
    @{ Name = "uninstall.ps1";      From = Join-Path $PSScriptRoot "installer\uninstall.ps1" },
    @{ Name = "version.txt";        From = Join-Path $stage "version.txt" }
)

$rc = @()
for ($i = 0; $i -lt $payload.Count; ++$i) {
    $rc += "$(101 + $i) RCDATA `"$($payload[$i].From.Replace('\', '\\'))`""
}

# The setup wears PhreeDaw's icon, taken from the exe.
Add-Type -AssemblyName System.Drawing
$icon = [System.Drawing.Icon]::ExtractAssociatedIcon($exe)
$iconFile = Join-Path $stage "setup.ico"
$stream = [System.IO.File]::Create($iconFile)
$icon.Save($stream)
$stream.Close()
$rc += "1 ICON `"$($iconFile.Replace('\', '\\'))`""
Set-Content -LiteralPath (Join-Path $stage "setup.rc") -Value $rc -Encoding ascii

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$target = Join-Path (Resolve-Path $Out) "PhreeDaw-$version-Setup.exe"
$source = Join-Path $PSScriptRoot "installer\setup.cpp"

$build = "call `"$vcvars`" >nul && cd /d `"$stage`" && rc /nologo setup.rc && " +
         "cl /nologo /O2 /EHsc /std:c++17 /DUNICODE /D_UNICODE `"$source`" setup.res " +
         "/Fe`"$target`" /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTUAC:`"level='asInvoker' uiAccess='false'`" user32.lib"
cmd /c $build
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $target)) { throw "building the setup failed ($LASTEXITCODE)" }

Write-Output "setup $target ($([int]((Get-Item -LiteralPath $target).Length / 1KB)) KB, version $version)"
