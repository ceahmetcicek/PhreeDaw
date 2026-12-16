# PhreeDaw setup: installs for the current user (no admin) under
# %LOCALAPPDATA%\Programs\PhreeDaw, adds Start menu and Desktop shortcuts and
# an entry in Settings > Apps so it can be removed. Run by PhreeDaw-Setup.exe
# from the folder it unpacks into. User data (projects, settings, the User
# Library) is never touched.
param([switch]$Quiet)   # Setup.exe /quiet: no message at the end

$ErrorActionPreference = "Stop"

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$to = Join-Path $env:LOCALAPPDATA "Programs\PhreeDaw"
$exeName = "PhreeDaw M3.exe"
$version = (Get-Content (Join-Path $here "version.txt") -Raw).Trim()

# A running copy keeps its exe locked: ask it to close first.
Get-Process -Name "PhreeDaw M3" -ErrorAction SilentlyContinue | ForEach-Object {
    $_.CloseMainWindow() | Out-Null
    if (-not $_.WaitForExit(15000)) { throw "PhreeDaw is still running. Close it and run the setup again." }
}

New-Item -ItemType Directory -Force -Path $to | Out-Null

Copy-Item -LiteralPath (Join-Path $here "PhreeDawM3.exe") -Destination (Join-Path $to $exeName) -Force
foreach ($file in @("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll", "uninstall.ps1", "version.txt")) {
    Copy-Item -LiteralPath (Join-Path $here $file) -Destination (Join-Path $to $file) -Force
}

$exe = Join-Path $to $exeName
$shell = New-Object -ComObject WScript.Shell

foreach ($lnk in @(
    (Join-Path ([Environment]::GetFolderPath("Programs")) "PhreeDaw.lnk"),
    (Join-Path ([Environment]::GetFolderPath("Desktop")) "PhreeDaw.lnk"))) {
    $shortcut = $shell.CreateShortcut($lnk)
    $shortcut.TargetPath = $exe
    $shortcut.WorkingDirectory = $to
    $shortcut.IconLocation = "$exe,0"
    $shortcut.Description = "PhreeDaw"
    $shortcut.Save()
}

# .phd projects open in PhreeDaw (per user; a running PhreeDaw takes the file).
$classes = "HKCU:\Software\Classes"
New-Item -Path "$classes\.phd" -Force | Out-Null
Set-ItemProperty -Path "$classes\.phd" -Name "(default)" -Value "PhreeDaw.Project"
New-Item -Path "$classes\PhreeDaw.Project\DefaultIcon" -Force | Out-Null
New-Item -Path "$classes\PhreeDaw.Project\shell\open\command" -Force | Out-Null
Set-ItemProperty -Path "$classes\PhreeDaw.Project" -Name "(default)" -Value "PhreeDaw Project"
Set-ItemProperty -Path "$classes\PhreeDaw.Project\DefaultIcon" -Name "(default)" -Value "`"$exe`",0"
Set-ItemProperty -Path "$classes\PhreeDaw.Project\shell\open\command" -Name "(default)" -Value "`"$exe`" `"%1`""

# Tell Explorer, so the icon and the double-click work without a sign-out.
Add-Type -Namespace PhreeDaw -Name Shell -MemberDefinition '[DllImport("shell32.dll")] public static extern void SHChangeNotify(int e, uint f, System.IntPtr a, System.IntPtr b);'
[PhreeDaw.Shell]::SHChangeNotify(0x08000000, 0, [System.IntPtr]::Zero, [System.IntPtr]::Zero)

$key = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\PhreeDaw"
New-Item -Path $key -Force | Out-Null
$uninstall = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $to 'uninstall.ps1')`""
$values = @{
    DisplayName     = "PhreeDaw"
    DisplayVersion  = $version
    Publisher       = "PhreeDaw"
    DisplayIcon     = "$exe,0"
    InstallLocation = $to
    UninstallString = $uninstall
    QuietUninstallString = $uninstall
}
foreach ($name in $values.Keys) { Set-ItemProperty -Path $key -Name $name -Value $values[$name] }
Set-ItemProperty -Path $key -Name NoModify -Value 1 -Type DWord
Set-ItemProperty -Path $key -Name NoRepair -Value 1 -Type DWord
$size = [int] ((Get-ChildItem -LiteralPath $to -File | Measure-Object Length -Sum).Sum / 1KB)
Set-ItemProperty -Path $key -Name EstimatedSize -Value $size -Type DWord

if ($Quiet) { exit 0 }

Add-Type -AssemblyName System.Windows.Forms
[System.Windows.Forms.MessageBox]::Show("PhreeDaw $version is installed.`nStart it from the Start menu or the Desktop shortcut.", "PhreeDaw") | Out-Null
