# Removes Dragon Quest Monsters - Joker 2 Enhanced: the installed folder, and the shortcuts and Add/Remove entry that belong to it
# (saves only if you agree). DQM_UNINSTALL_AUTO=<folder> answers Yes to everything and keeps the saves there (tests).
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
$Dest = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$App = 'Dragon Quest Monsters - Joker 2 Enhanced'; $Short = 'DQM J2 Enhanced'
$Key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\DQM-J2-Enhanced'
function Ask($t, $b) { if ($env:DQM_UNINSTALL_AUTO) { return 'Yes' }; return [System.Windows.Forms.MessageBox]::Show($t, $App, $b, 'Question') }
function Tell($t) { if ($env:DQM_UNINSTALL_AUTO) { Write-Output $t } else { [void][System.Windows.Forms.MessageBox]::Show($t, $App, 'OK', 'Information') } }
if (Test-Path (Join-Path $Dest '.git')) { Tell "$Dest is a development checkout (it has a .git folder): nothing is removed."; exit 1 }
$running = Get-Process dqm -ErrorAction SilentlyContinue | Where-Object { $_.Path -like (Join-Path $Dest 'game\*') }
if ($running) { Tell 'The game is still running. Close it first, then uninstall again.'; exit 1 }
if ((Ask "Remove $App and its files from`n$Dest ?" 'YesNo') -ne 'Yes') { return }
$keep = $false
if (Test-Path (Join-Path $Dest 'dqm.sav')) {
    $a = Ask "Keep your save file and settings? (They are copied to your Documents folder.)" 'YesNoCancel'
    if ($a -eq 'Cancel') { return }
    $keep = $a -eq 'Yes'
}
if ($keep) {                                     # any copy that fails stops here: nothing is removed
    $bk = if ($env:DQM_UNINSTALL_AUTO) { $env:DQM_UNINSTALL_AUTO } else { Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'DQM-J2-Enhanced-saves' }
    if (Test-Path (Join-Path $bk 'dqm.sav')) { $bk = Join-Path $bk (Get-Date -Format 'yyyyMMdd-HHmmss') }     # an earlier backup stays
    New-Item -ItemType Directory -Force -Path $bk | Out-Null
    foreach ($f in 'dqm.sav', 'settings.ini', 'controls.ini') { if (Test-Path (Join-Path $Dest $f)) { Copy-Item -LiteralPath (Join-Path $Dest $f) -Destination $bk -Force } }
    if (Test-Path (Join-Path $Dest 'screenshots')) { Copy-Item -LiteralPath (Join-Path $Dest 'screenshots') -Destination $bk -Recurse -Force }
}
# shortcuts and the Add/Remove entry: only those of this folder, another installation keeps its own
$entry = Get-ItemProperty -Path $Key -ErrorAction SilentlyContinue
if ($entry -and $entry.InstallLocation -eq $Dest) {
    Remove-Item -LiteralPath (Join-Path ([Environment]::GetFolderPath('Desktop')) "$Short.lnk") -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath (Join-Path ([Environment]::GetFolderPath('Programs')) $Short) -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item -Path $Key -Recurse -Force -ErrorAction SilentlyContinue
}
# the folder this script lives in cannot delete itself while running: let a detached cmd do it
Set-Location $env:TEMP
[Environment]::CurrentDirectory = $env:TEMP      # the process's own folder too, or the last box keeps it locked
Start-Process cmd.exe -ArgumentList '/c', "ping 127.0.0.1 -n 3 >nul & rmdir /s /q `"$Dest`"" -WindowStyle Hidden -WorkingDirectory $env:TEMP
Tell "$App was removed."
