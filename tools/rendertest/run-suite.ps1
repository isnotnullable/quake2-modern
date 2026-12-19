# Renderer test suite (Windows)
#
#   .\run-suite.ps1 -GameDir G:\Games\quake2 [-Renderers soft,gl,vk] [-Demos demo1,sp_base1]
#                   [-Ffmpeg C:\ffmpeg\bin\ffmpeg.exe] [-Video 4] [-Out results]
#
# Plays each demo once in every renderer at the same time, all three at a
# fixed 100 frames of game time a second (whatever speed the renderer really
# runs at), and rtcompare compares them frame by frame as they play.  Windows
# stay hidden (test_background 2), so the PC stays usable, but the run takes
# every core: don't benchmark at the same time.
#
# TestDir (this script's folder unless given) holds the build: quake2.exe,
# ref_*.dll, SDL3.dll, rtcompare.exe, baseq2\game.dll (gamex86.dll in the
# old 32-bit build), and the demos in
# baseq2\demos\<name>.dm2 (demos.txt lists them).  The pak files are read from
# GameDir through "cddir"; nothing there is written.  An empty
# baseq2\config.cfg in TestDir keeps the player's settings out of the test.
#
# Per demo, in Out: <demo>.csv (every frame's difference for every pair of
# renderers), <demo>.json (the summary), <demo>-worst-*.png (the worst frames
# side by side with their RGB difference), <demo>.mp4 (every Nth frame as a
# grid: renderers on top, RGB differences below; -Video 0 for none), and
# <demo>_<renderer>.frames.csv (each frame's pixel hash, for checking
# another machine or another run with compare-hashes.py).  report.py turns a
# results folder into charts and a summary table.
param(
    [string]$TestDir = '',
    [Parameter(Mandatory=$true)][string]$GameDir,
    [string[]]$Renderers = @('soft', 'gl', 'vk'),
    [string[]]$Demos = @(),
    [string]$Out = '',
    [string]$Ffmpeg = 'ffmpeg',
    [int]$Fps = 100,
    [int]$Mode = 13,
    [int]$Video = 4,
    [int]$Port = 5800,
    [int]$TimeoutMinutes = 600
)
$ErrorActionPreference = 'Stop'
# $PSScriptRoot is empty in a param default under Windows PowerShell 5.1
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $TestDir) { $TestDir = $here }
$exe = Join-Path $TestDir 'quake2.exe'
$rtc = Join-Path $TestDir 'rtcompare.exe'
if (-not $Out) { $Out = Join-Path $TestDir 'results' }
New-Item -ItemType Directory -Path $Out -Force | Out-Null
$Out = (Resolve-Path $Out).Path
$outFwd = $Out -replace '\\', '/'
$cfg = Join-Path $TestDir 'baseq2\config.cfg'
if (-not (Test-Path $cfg)) { New-Item -ItemType File -Path $cfg -Force | Out-Null }
if ($Renderers.Count -eq 1 -and $Renderers[0] -match ',') { $Renderers = $Renderers[0] -split ',' }
if ($Demos.Count -eq 1 -and $Demos[0] -match ',') { $Demos = $Demos[0] -split ',' }
if ($Demos.Count -eq 0) {
    $list = Join-Path $here 'demos.txt'
    $Demos = Get-Content $list | Where-Object { $_ -match '^\s*[a-z0-9_]' } | ForEach-Object { ($_ -split '\s+')[0] }
}
$suiteStart = Get-Date
foreach ($demo in $Demos) {
    Write-Host "== $demo ($($Renderers -join ', '))"
    $start = Get-Date
    $send = @()
    $cmp = $null
    if ($Renderers.Count -gt 1) {
        $cargs = @('--port', "$Port", '--streams', "$($Renderers.Count)", '--out', "$outFwd/$demo",
            '--video', "$Video", '--order', ($Renderers -join ','), '--ffmpeg', $Ffmpeg)
        $cmp = Start-Process -FilePath $rtc -ArgumentList $cargs -WorkingDirectory $TestDir -PassThru -WindowStyle Hidden `
            -RedirectStandardOutput (Join-Path $Out "$demo.rtcompare.log") -RedirectStandardError (Join-Path $Out "$demo.rtcompare.err")
        Start-Sleep -Seconds 1
        $send = @('+set', 'capture_send', "127.0.0.1:$Port")
    }
    $procs = @()
    foreach ($ref in $Renderers) {
        $qargs = @('+set', 'basedir', $TestDir, '+set', 'cddir', $GameDir,
            '+set', 'test_background', '2', '+set', 'vid_ref', $ref, '+set', 'vid_fullscreen', '0',
            '+set', 'sw_mode', "$Mode", '+set', 'gl_mode', "$Mode", '+set', 'sw_texfilter', '1',
            '+set', 's_initsound', '0', '+set', 'capture_fps', "$Fps", '+set', 'capture_quit', '1') + $send +
            @('+capture', "$demo.dm2", "$outFwd/${demo}_$ref")
        $procs += Start-Process -FilePath $exe -ArgumentList $qargs -WorkingDirectory $TestDir -PassThru
    }
    foreach ($p in $procs) {
        if (-not $p.WaitForExit($TimeoutMinutes * 60 * 1000)) { $p.Kill(); Write-Host '   timed out' }
    }
    if ($cmp) {
        if (-not $cmp.WaitForExit(600 * 1000)) { $cmp.Kill() }
        Get-Content (Join-Path $Out "$demo.rtcompare.log") | Select-Object -Last 4 | ForEach-Object { Write-Host "   $_" }
    }
    foreach ($ref in $Renderers) {
        $f = Join-Path $Out "${demo}_$ref.frames.csv"
        $n = if (Test-Path $f) { (Get-Content $f | Measure-Object -Line).Lines - 2 } else { 0 }
        Write-Host "   ${ref}: $n frames"
    }
    Write-Host ("   {0:N0} s" -f ((Get-Date) - $start).TotalSeconds)
}
Write-Host ("suite: {0:N1} minutes" -f ((Get-Date) - $suiteStart).TotalMinutes)
