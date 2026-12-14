# In-game updater, two steps, started by the game (no console window):
#   -Mode Stage   downloads release <Tag> and builds it from your ROM in <folder>\update\stage WHILE THE GAME KEEPS RUNNING; progress goes to update\status.txt
#   -Mode Finish  after the game closed: keeps the old version in update\previous\<old version>, swaps the new files in and starts the game
#   powershell -File installer\update.ps1 -Mode Stage|Finish -Tag v0.2.0 [-Dest <folder>] [-WaitProcess <process id>]
# Only the source parts, game\dqm.exe / SDL3.dll and the extracted game files are replaced; the ROM, save and settings are never touched.
# DQM_UPDATE_ZIP=<release zip on this PC> takes that instead of downloading (tests).
param(
    [Parameter(Mandatory = $true)][ValidateSet('Stage', 'Finish')][string]$Mode,
    [Parameter(Mandatory = $true)][string]$Tag,
    [string]$Dest = '',
    [int]$WaitProcess = 0
)
$ErrorActionPreference = 'Stop'
$env:PSModulePath = "$env:USERPROFILE\Documents\WindowsPowerShell\Modules;$env:ProgramFiles\WindowsPowerShell\Modules;$env:windir\System32\WindowsPowerShell\v1.0\Modules"   # a PowerShell 7 parent leaves a path that Windows PowerShell cannot load its cmdlets from
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
$Repo = 'mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced'
if ($Tag -notmatch '^v\d+\.\d+\.\d+$') { Write-Output "not a version tag: $Tag"; exit 1 }     # it goes into paths and addresses
if (-not $Dest) { $Dest = Split-Path -Parent $PSScriptRoot }
$Dest = [IO.Path]::GetFullPath($Dest)
$Game = Join-Path $Dest 'game'
$Upd = Join-Path $Dest 'update'; $Stage = Join-Path $Upd 'stage'
New-Item -ItemType Directory -Force -Path $Upd | Out-Null
$Log = Join-Path $Upd 'update.log'; $StatusFile = Join-Path $Upd 'status.txt'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$Parts = @('Install.bat', 'Update.bat', 'LICENSE', 'NOTICE', 'VERSION', 'README.md', 'Cargo.toml', 'Cargo.lock', '.gitattributes', 'installer', 'scripts', 'src', 'tools', 'docs', 'release')

function St([string]$state, [int]$pct, [string]$text) {
    Add-Content -LiteralPath $Log -Value ("{0} [{1}] {2}% {3}" -f (Get-Date -Format 's'), $state, $pct, $text)
    [IO.File]::WriteAllText($StatusFile, "$state`n$pct`n$text`n")
}
function Get-Code([string]$Path) {                # the game code at offset 0x0C of a ROM or of header.bin
    try { $b = New-Object byte[] 16; $f = [IO.File]::OpenRead($Path); try { [void]$f.Read($b, 0, 16) } finally { $f.Close() }; return [Text.Encoding]::ASCII.GetString($b, 12, 4) }
    catch { return '' }
}
function Find-Rom {
    $want = Get-Code (Join-Path $Dest 'extracted\header.bin')
    $all = @(Join-Path $Dest 'roms\game.nds') + @(Get-ChildItem -LiteralPath (Join-Path $Dest 'roms') -Filter *.nds -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    foreach ($r in $all) { if ((Test-Path -LiteralPath $r) -and (-not $want -or (Get-Code $r) -eq $want)) { return $r } }
    throw 'No ROM found in the roms folder: run Install.bat once.'
}
function Get-Ver { $v = Join-Path $Dest 'VERSION'; if (Test-Path $v) { return (Get-Content $v -Raw).Trim() } else { return 'unknown' } }
function Copy-Over([string]$From, [string]$To) {  # a file or a whole folder takes the place of what is there
    if ((Get-Item -LiteralPath $From).PSIsContainer -and (Test-Path -LiteralPath $To)) { Remove-Item -LiteralPath $To -Recurse -Force }
    Copy-Item -LiteralPath $From -Destination $To -Recurse -Force
}

try {
    if (Test-Path (Join-Path $Dest '.git')) { throw 'This folder is a source checkout: update it with git (Update.bat).' }
    if ($Mode -eq 'Stage') {
        Set-Content -LiteralPath $Log -Value "update to $Tag started $(Get-Date -Format s)"
        $ver = $Tag.TrimStart('v'); $rom = Find-Rom
        St 'working' 3 'Downloading the new version'
        $zip = Join-Path $env:TEMP "dqm-update-$ver.zip"; $tmp = Join-Path $env:TEMP "dqm-update-$ver"
        if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
        if ($env:DQM_UPDATE_ZIP) { Copy-Item -LiteralPath $env:DQM_UPDATE_ZIP -Destination $zip -Force }
        else {
            try { Invoke-WebRequest -Uri "https://github.com/$Repo/releases/download/$Tag/release-$ver.zip" -OutFile $zip -UseBasicParsing }
            catch { Add-Content $Log "download failed: $_"; throw 'The download did not work (no internet, or the release is not public).' }
        }
        [IO.Compression.ZipFile]::ExtractToDirectory($zip, $tmp); Remove-Item $zip -Force
        if (-not (Test-Path (Join-Path $tmp 'src\app\front.c'))) { throw 'The download is not a release of this project.' }
        foreach ($bad in '*.exe', '*.dll', '*.nds') { if (Get-ChildItem -LiteralPath $tmp -Recurse -Filter $bad -ErrorAction SilentlyContinue) { throw "The download contains $bad files: refused." } }

        St 'working' 8 'Preparing the build folder'
        if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
        New-Item -ItemType Directory -Force -Path (Join-Path $Stage 'roms') | Out-Null
        foreach ($p in $Parts) { $s = Join-Path $tmp $p; if (Test-Path $s) { Copy-Item -LiteralPath $s -Destination (Join-Path $Stage $p) -Recurse -Force } }
        Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
        Copy-Item -LiteralPath $rom -Destination (Join-Path $Stage 'roms\game.nds') -Force
        $deps = Join-Path $Dest 'deps\sdl3'; if (Test-Path $deps) { New-Item -ItemType Directory -Force -Path (Join-Path $Stage 'deps') | Out-Null; Copy-Item -LiteralPath $deps -Destination (Join-Path $Stage 'deps\sdl3') -Recurse -Force }

        St 'working' 12 'Building (a few minutes, you can keep playing)'
        $steps = @{ 'Checking the build tools' = 15; 'Reading your ROM' = 30; 'Recompiling the game code' = 40; 'Putting the game folder together' = 92; 'Done' = 97 }
        $ErrorActionPreference = 'Continue'                      # cargo writes progress to stderr, which must not abort the script
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Stage 'installer\prepare.ps1') -Rom (Join-Path $Stage 'roms\game.nds') -Dest $Stage 2>&1 | ForEach-Object {
            $line = "$_"; Add-Content -LiteralPath $Log -Value $line
            if ($line -match '^== (.+)$') { $k = $Matches[1]; $pct = if ($steps.ContainsKey($k)) { $steps[$k] } else { 50 }; St 'working' $pct $k }
        }
        $ec = $LASTEXITCODE; $ErrorActionPreference = 'Stop'
        if ($ec -ne 0 -or -not (Test-Path (Join-Path $Stage 'game\dqm.exe'))) { throw 'The new version could not be built (see update\update.log).' }
        St 'ready' 100 "Version $ver is ready"
    }
    else {
        if ($WaitProcess) { Wait-Process -Id $WaitProcess -Timeout 60 -ErrorAction SilentlyContinue }
        if (-not (Test-Path (Join-Path $Stage 'game\dqm.exe')) -or -not (Test-Path (Join-Path $Stage 'extracted'))) { throw 'There is no prepared update (update\stage).' }
        $old = Get-Ver; $prev = Join-Path $Upd "previous\$old"
        if (Test-Path $prev) { Remove-Item -Recurse -Force $prev }
        New-Item -ItemType Directory -Force -Path $prev | Out-Null
        $swap = $Parts + @('game', 'extracted')
        foreach ($p in $swap) { $s = Join-Path $Dest $p; if (Test-Path -LiteralPath $s) { Copy-Item -LiteralPath $s -Destination (Join-Path $prev $p) -Recurse -Force } }
        try {
            foreach ($p in $swap) { $s = Join-Path $Stage $p; if (Test-Path -LiteralPath $s) { Copy-Over $s (Join-Path $Dest $p) } }
        } catch {
            Add-Content $Log "swap failed, restoring: $_"
            foreach ($p in $swap) { $s = Join-Path $prev $p; if (Test-Path -LiteralPath $s) { Copy-Over $s (Join-Path $Dest $p) } }
            throw
        }
        Remove-Item -Recurse -Force $Stage -ErrorAction SilentlyContinue
        Add-Content $Log "updated $old -> $Tag"
        Start-Process -FilePath (Join-Path $Game 'dqm.exe') -WorkingDirectory $Game
    }
} catch {
    St 'error' 0 ($_.Exception.Message)
    if ($Mode -eq 'Finish') { $exe = Join-Path $Game 'dqm.exe'; if (Test-Path $exe) { Start-Process -FilePath $exe -WorkingDirectory $Game } }     # never leave the player without a game
    exit 1
}
