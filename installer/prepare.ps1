# Builds the PC game from the user's own ROM inside an installed project folder. Called by the setup wizard (or by hand):
#   powershell -File installer\prepare.ps1 -Rom "C:\path\game.nds" [-Dest <folder with this project>]
# Output lines starting with "== " are the progress steps the wizard shows.
param(
    [Parameter(Mandatory = $true)][string]$Rom,
    [string]$Dest = ''                         # default: the folder this script's folder is in
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'      # the progress bar makes Invoke-WebRequest and Expand-Archive very slow in Windows PowerShell
if (-not $Dest) { $Dest = Split-Path -Parent $PSScriptRoot }
$Dest = [IO.Path]::GetFullPath($Dest)
Set-Location $Dest

$Sdl = @{
    Version = '3.4.22'
    Url     = 'https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-VC.zip'
    Sha256  = '8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b'
}

function Update-Path {                       # tools installed a moment ago are not in this process' PATH yet
    $m = [Environment]::GetEnvironmentVariable('Path', 'Machine'); $u = [Environment]::GetEnvironmentVariable('Path', 'User')
    $parts = @($env:Path -split ';') + @($m -split ';') + @($u -split ';') + @("$env:USERPROFILE\.cargo\bin", "$env:ProgramFiles\LLVM\bin")
    $env:Path = (($parts | Where-Object { $_ } | Select-Object -Unique) -join ';')
}
function Test-Tool([string]$Name) { return [bool](Get-Command $Name -ErrorAction SilentlyContinue) }
function Test-BuildTools {
    $vw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vw)) { return $false }
    $p = & $vw -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    return [bool]$p
}
function Install-WithWinget([string]$Id, [string]$Extra = '') {
    if (-not (Test-Tool 'winget')) { throw "winget is missing (it comes with Windows 10/11 'App Installer'). Install $Id by hand and run setup again." }
    $args = @('install', '--id', $Id, '-e', '--accept-package-agreements', '--accept-source-agreements', '--silent') ; if ($Extra) { $args += @('--override', $Extra) }
    & winget @args
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne -1978335189) { throw "winget could not install $Id (exit $LASTEXITCODE)." }   # -1978335189: already installed
}

# only these two releases were tested; refused before anything is installed or written
$Rom = (Resolve-Path -LiteralPath $Rom).ProviderPath
$head = New-Object byte[] 16
$hf = [IO.File]::OpenRead($Rom)
try { [void]$hf.Read($head, 0, 16) } finally { $hf.Close() }
$code = [Text.Encoding]::ASCII.GetString($head, 12, 4) -replace '[^A-Za-z0-9]', ''
if ($code -ne 'CJRP' -and $code -ne 'CJRE') { throw "This ROM has the game code '$code'. Only the European (CJRP) and USA (CJRE) releases of Dragon Quest Monsters: Joker 2 are supported." }

Write-Output '== Checking the build tools'
Update-Path
if (-not (Test-BuildTools)) {
    Write-Output '   Installing the Visual Studio C++ build tools (a few GB, Windows asks for permission)'
    Install-WithWinget 'Microsoft.VisualStudio.2022.BuildTools' '--wait --quiet --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended'
}
if (-not (Test-Tool 'cargo')) {
    Write-Output '   Installing Rust'
    Install-WithWinget 'Rustlang.Rustup'; Update-Path
    & rustup default stable-msvc
}
if (-not (Test-Tool 'clang')) {
    Write-Output '   Installing LLVM (clang)'
    Install-WithWinget 'LLVM.LLVM'; Update-Path
}
Update-Path
foreach ($t in 'cargo', 'clang') { if (-not (Test-Tool $t)) { throw "$t was installed but is not found. Restart setup (or sign out and in again)." } }

$sdlDir = Join-Path $Dest "deps\sdl3\SDL3-$($Sdl.Version)"
if (-not (Test-Path (Join-Path $sdlDir 'include\SDL3\SDL.h'))) {
    Write-Output '   Downloading SDL3 (window and input library)'
    $zip = Join-Path $env:TEMP "sdl3-$($Sdl.Version).zip"
    Invoke-WebRequest -Uri $Sdl.Url -OutFile $zip -UseBasicParsing
    $sha = [Security.Cryptography.SHA256]::Create(); $fs = [IO.File]::OpenRead($zip)
    try { $h = ([BitConverter]::ToString($sha.ComputeHash($fs)) -replace '-', '').ToLower() } finally { $fs.Close() }
    if ($h -ne $Sdl.Sha256) { Remove-Item $zip -Force; throw "The SDL3 download does not match its checksum ($h). Try again later." }
    New-Item -ItemType Directory -Force -Path (Join-Path $Dest 'deps\sdl3') | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $out = Join-Path $Dest 'deps\sdl3'; if (Test-Path $sdlDir) { Remove-Item -Recurse -Force $sdlDir }
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $out)
    Remove-Item $zip -Force
}
$env:SDL3_DIR = $sdlDir

Write-Output '== Reading your ROM'
$romDir = Join-Path $Dest 'roms'; New-Item -ItemType Directory -Force -Path $romDir | Out-Null
$romTarget = Join-Path $romDir 'game.nds'
if ([IO.Path]::GetDirectoryName($Rom) -eq $romDir) { $romTarget = $Rom }          # already there (a development checkout): used as it is
else { Copy-Item -LiteralPath $Rom -Destination $romTarget -Force }              # no other file in the folder is touched
& cargo run --release -p ndsx -- $romTarget
if ($LASTEXITCODE -ne 0) { throw 'The ROM could not be read (is it a Nintendo DS ROM?).' }

Write-Output '== Recompiling the game code'
if (Test-Path build) { Remove-Item -Recurse -Force build }
$env:EXTRACTED = ''; $env:BUILD = ''
& cmd.exe /c ".\scripts\build.bat"
if ($LASTEXITCODE -ne 0) { throw 'Building the game failed (see the log).' }
if (-not (Test-Path 'build\dqm.exe')) { throw 'The game program was not built (SDL3 missing?).' }

Write-Output '== Putting the game folder together'
# the program looks one folder up: extracted\, roms\, the save file and the settings are in the installed folder itself
$game = Join-Path $Dest 'game'; New-Item -ItemType Directory -Force -Path $game | Out-Null
Copy-Item 'build\dqm.exe', 'build\SDL3.dll', 'build\dqmpack.exe' -Destination $game -Force      # dqmpack: texts, tables and pictures for mods
if (-not (Test-Path (Join-Path $Dest '.git'))) {                                  # a development checkout keeps its build
    Remove-Item -Recurse -Force 'build', 'target' -ErrorAction SilentlyContinue   # the lifted code is derived from the ROM: not kept around
}
Write-Output '== Done'
