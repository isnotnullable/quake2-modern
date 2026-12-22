# Full regression of a Windows build against another (Windows PowerShell 5.1
# or PowerShell 7).
#
#   .\run-regression.ps1 -GameDir G:\Games\quake2 [-New x64] [-Old x86]
#                        [-Steps suite,hashes,bench,gamebench,saves,smoke]
#                        [-Demos demo1,sp_base1] [-Ffmpeg C:\ffmpeg\bin\ffmpeg.exe]
#
# New and Old are test folders laid out like the renderer suite's TestDir
# (quake2.exe, ref_*.dll, SDL3.dll, rtcompare.exe, baseq2\game.dll or
# baseq2\gamex86.dll, modern\, baseq2\demos\*.dm2).  By default they are the
# x64 and x86 folders next to this script: the 64-bit build under test and
# the 32-bit build of the same commit as the reference.  GameDir is the
# folder that holds baseq2\pak*.pak (and baseq2\players); nothing there is
# written.  Everything goes to <this folder>\results\<step>.
#
# Steps:
#   suite      tools/rendertest's suite on New: every demo in demos.txt in
#              software, OpenGL and Vulkan, compared frame by frame
#   hashes     the same demos on Old, so every frame's pixel hash in every
#              renderer can be checked between the builds (report.py
#              --hashes, or compare-hashes below)
#   bench      tools/benchmark's timedemos (demo1, stress) on both, 3 runs
#   gamebench  game code on base1, base2 and jail1: New's own game.dll,
#              Old's gamex86.dll natively and the same gamex86.dll through
#              bridge32 in New; the Modern game too.  Every frame's world
#              checksum is compared.  Then a mod folder holding only that
#              gamex86.dll must run it through bridge32 with sv_bridge32
#              left at its default
#   saves      save and load on New (and a save from Old must be refused)
#   smoke      every renderer starts, loads a map with sound on, plays a
#              cinematic, and quits cleanly
#
# A summary is written to results\summary.txt; any failure is named there
# and the script exits with 1.
param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [string]$New = '',
    [string]$Old = '',
    [string[]]$Steps = @('smoke', 'saves', 'gamebench', 'bench', 'suite', 'hashes'),
    [string[]]$Demos = @(),
    [string]$Ffmpeg = 'ffmpeg',
    [int]$Runs = 3
)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $New) { $New = Join-Path $here 'x64' }
if (-not $Old) { $Old = Join-Path $here 'x86' }
$New = (Resolve-Path $New).Path
$Old = (Resolve-Path $Old).Path
$GameDir = (Resolve-Path $GameDir).Path
if ($Steps.Count -eq 1 -and $Steps[0] -match ',') { $Steps = $Steps[0] -split ',' }
if ($Demos.Count -eq 1 -and $Demos[0] -match ',') { $Demos = $Demos[0] -split ',' }
$res = Join-Path $here 'results'
New-Item -ItemType Directory -Force $res | Out-Null
$summary = New-Object System.Collections.Generic.List[string]
$failed = 0

function Note([string]$line) { Write-Host $line; $summary.Add($line) }
function Fail([string]$line) { Note "FAIL $line"; $script:failed++ }

# one quake2.exe run, hidden, with a log; returns the exit code
function Q2([string]$dir, [string]$tag, [string[]]$qargs, [int]$minutes = 15) {
    $log = Join-Path $res "$tag.log"
    # logfile 2: the console goes to <gamedir>\qconsole.log, flushed after
    # every line, so a crash still leaves it; it is kept as <tag>.console.log
    foreach ($g in @('baseq2', 'modern')) { Remove-Item (Join-Path $dir "$g\qconsole.log") -ErrorAction SilentlyContinue }
    # every run is silent: no sound unless a step turns it on (smoke does,
    # at volume 0, to check that sound starts)
    $all = @('+set', 'basedir', $dir, '+set', 'cddir', $GameDir, '+set', 'logfile', '2', '+set', 's_initsound', '0') + $qargs
    $p = Start-Process -FilePath (Join-Path $dir 'quake2.exe') -ArgumentList $all -WorkingDirectory $dir `
        -RedirectStandardOutput $log -RedirectStandardError "$log.err" -PassThru -WindowStyle Hidden
    # read the handle now, or ExitCode stays empty after the process ends
    $null = $p.Handle
    if (-not $p.WaitForExit($minutes * 60 * 1000)) { $p.Kill(); Fail "$tag timed out after $minutes min"; return -1 }
    $code = $p.ExitCode
    $p.Dispose(); $p = $null
    foreach ($g in @('baseq2', 'modern')) {
        $c = Join-Path $dir "$g\qconsole.log"
        if (Test-Path $c) { Copy-Item $c (Join-Path $res "$tag.console.log") -Force }
    }
    return $code
}

# a log that mentions an error, a crash or a failed load
function LogProblems([string]$tag) {
    $log = Join-Path $res "$tag.log"
    $hits = Select-String -Path $log, "$log.err", (Join-Path $res "$tag.console.log") -Pattern 'ERROR|Error:|failed to load|couldn''t|crash|exception|access violation' -ErrorAction SilentlyContinue |
        ForEach-Object { $_.Line.Trim() } | Select-Object -First 5
    return ($hits -join ' / ')
}

# an empty config keeps the player's settings out of every test folder
foreach ($d in @($New, $Old)) {
    foreach ($g in @('baseq2', 'modern')) {
        $cfg = Join-Path $d "$g\config.cfg"
        if (-not (Test-Path $cfg)) { New-Item -ItemType File -Path $cfg -Force | Out-Null }
    }
}
$bits = @{}
foreach ($d in @($New, $Old)) {
    # PE header: machine 0x8664 is x64, 0x14c is x86
    $b = [System.IO.File]::ReadAllBytes((Join-Path $d 'quake2.exe'))
    $pe = [BitConverter]::ToInt32($b, 0x3c)
    $m = [BitConverter]::ToUInt16($b, $pe + 4)
    $bits[$d] = if ($m -eq 0x8664) { 'x64' } elseif ($m -eq 0x14c) { 'x86' } else { ('machine 0x{0:x}' -f $m) }
    $b = $null
}
Note "New: $New ($($bits[$New]))"
Note "Old: $Old ($($bits[$Old]))"
Note "GameDir: $GameDir"
Note "started $(Get-Date -Format s)"

# ------------------------------------------------------------------ smoke
if ($Steps -contains 'smoke') {
    Note '== smoke'
    foreach ($ref in @('soft', 'gl', 'vk')) {
        $tag = "smoke-$ref"
        $code = Q2 $New $tag @('+set', 'test_background', '2', '+set', 'vid_ref', $ref, '+set', 'vid_fullscreen', '0',
            '+set', 's_initsound', '1', '+set', 's_volume', '0', '+map', 'base1', '+wait', '300', '+screenshot', '+wait', '20',
            '+map', 'ntro.cin', '+wait', '300', '+quit') 5
        $p = LogProblems $tag
        if ($code -ne 0 -or $p) { Fail "$tag exit $code $p" } else { Note "ok   $tag" }
    }
}

# ------------------------------------------------------------------ saves
if ($Steps -contains 'saves') {
    Note '== saves'
    $tag = 'saves-new'
    $code = Q2 $New $tag @('+set', 'test_background', '2', '+set', 'vid_ref', 'soft', '+set', 'vid_fullscreen', '0',
        '+set', 's_initsound', '0', '+map', 'base1', '+wait', '200', '+save', 'regress', '+wait', '50',
        '+load', 'regress', '+wait', '200', '+map', 'base2', '+wait', '200', '+load', 'regress', '+wait', '200', '+quit') 5
    $p = LogProblems $tag
    $sav = Join-Path $New 'baseq2\save\regress\game.ssv'
    if ($code -ne 0 -or $p -or -not (Test-Path $sav)) { Fail "$tag exit $code save there: $(Test-Path $sav) $p" } else { Note "ok   $tag (saved, loaded, loaded again from another map)" }
    # a save made by the other build must be refused, not loaded
    $src = Join-Path $Old 'baseq2\save\regress'
    $tag = 'saves-old'
    $code = Q2 $Old $tag @('+set', 'test_background', '2', '+set', 'vid_ref', 'soft', '+set', 'vid_fullscreen', '0',
        '+set', 's_initsound', '0', '+map', 'base1', '+wait', '200', '+save', 'regress', '+wait', '50', '+quit') 5
    if (Test-Path $src) {
        $dst = Join-Path $New 'baseq2\save\regold'
        if (Test-Path $dst) { Remove-Item -Recurse -Force $dst }
        Copy-Item -Recurse $src $dst
        $tag = 'saves-cross'
        $code = Q2 $New $tag @('+set', 'test_background', '2', '+set', 'vid_ref', 'soft', '+set', 'vid_fullscreen', '0',
            '+set', 's_initsound', '0', '+load', 'regold', '+wait', '200', '+quit') 5
        $log = (Get-Content (Join-Path $res "$tag.console.log") -Raw -ErrorAction SilentlyContinue) + ''
        if ($code -ne 0 -and -not ($log -match 'older version')) { Fail "${tag}: the other build's save crashed the game (exit $code)" }
        elseif ($log -match 'older version') { Note "ok   $tag (the other build's save is refused: older version)" }
        elseif ($bits[$New] -ne $bits[$Old]) { Fail "${tag}: a $($bits[$Old]) save was loaded by the $($bits[$New]) build" }
        else { Note "note ${tag}: same architecture, the save loaded" }
    } else { Fail 'saves-old: the reference build made no save' }
}

# -------------------------------------------------------------- gamebench
if ($Steps -contains 'gamebench') {
    Note '== gamebench'
    $gb = Join-Path $res 'gamebench'
    New-Item -ItemType Directory -Force $gb | Out-Null
    $gbFwd = $gb -replace '\\', '/'
    # the reference build's 32-bit game, for the bridged runs
    foreach ($g in @('baseq2', 'modern')) {
        $x86dll = Join-Path $Old "$g\gamex86.dll"
        if (Test-Path $x86dll) { Copy-Item $x86dll (Join-Path $New "$g\gamex86.dll") -Force }
    }
    $gbRuns = @(
        @{ name = 'native-new'; dir = $New; bridge = '0' },
        @{ name = 'native-old'; dir = $Old; bridge = '0' },
        @{ name = 'bridged';    dir = $New; bridge = '1' }
    )
    foreach ($game in @('baseq2', 'modern')) {
        foreach ($map in @('base1', 'base2', 'jail1')) {
            $files = @{}
            foreach ($r in $gbRuns) {
                $tag = "gb-$game-$map-$($r.name)"
                $out = "$gbFwd/$tag.txt"
                # no empty arguments: Start-Process drops them
                $ga = @('+set', 'dedicated', '1', '+set', 'coop', '1')
                if ($game -ne 'baseq2') { $ga += @('+set', 'game', $game) }
                $ga += @('+set', 'sv_bridge32', $r.bridge, '+map', $map, '+gamebench', '1000', $out, '+quit')
                $code = Q2 $r.dir $tag $ga 10
                $f = Join-Path $gb "$tag.txt"
                if (-not (Test-Path $f)) { Fail "$tag exit $code no result $(LogProblems $tag)"; continue }
                $files[$r.name] = $f
                Note ("     $tag " + (Get-Content $f -Tail 1))
            }
            # every frame's hash, edict count, position and health must agree
            if ($files.Count -eq 3) {
                $a = Get-Content $files['native-old'] | Where-Object { $_ -notmatch '^#' } | ForEach-Object { ($_ -split ' ')[0..5] -join ' ' }
                foreach ($k in @('bridged', 'native-new')) {
                    $b = Get-Content $files[$k] | Where-Object { $_ -notmatch '^#' } | ForEach-Object { ($_ -split ' ')[0..5] -join ' ' }
                    $diff = 0; $first = -1
                    for ($i = 0; $i -lt [Math]::Max($a.Count, $b.Count); $i++) {
                        if ($a[$i] -ne $b[$i]) { $diff++; if ($first -lt 0) { $first = $i } }
                    }
                    if ($k -eq 'bridged' -and $diff) { Fail "gamebench $game ${map}: bridged differs from native 32-bit on $diff lines, first line $first" }
                    elseif ($diff) { Note "note gamebench $game ${map}: native 64-bit differs from native 32-bit on $diff lines, first line $first" }
                    else { Note "ok   gamebench $game ${map}: $k matches native 32-bit on every frame" }
                    $b = $null
                }
                $a = $null
            }
        }
    }
    # a mod that ships only gamex86.dll runs it through bridge32 with no
    # sv_bridge32 set (the way a player starts it), not baseq2's game.dll
    $x86dll = Join-Path $Old 'baseq2\gamex86.dll'
    if (Test-Path $x86dll) {
        $modDir = Join-Path $New 'b32mod'
        New-Item -ItemType Directory -Force $modDir | Out-Null
        Copy-Item $x86dll (Join-Path $modDir 'gamex86.dll') -Force
        Remove-Item (Join-Path $modDir 'qconsole.log') -ErrorAction SilentlyContinue
        $tag = 'gb-b32mod-default'
        $ga = @('+set', 'dedicated', '1', '+set', 'coop', '1', '+set', 'game', 'b32mod',
            '+map', 'base1', '+gamebench', '100', "$gbFwd/$tag.txt", '+quit')
        $code = Q2 $New $tag $ga 10
        $logs = @((Join-Path $res "$tag.log"), (Join-Path $res "$tag.log.err"), (Join-Path $modDir 'qconsole.log'))
        if (Select-String -Path $logs -Pattern '\(32-bit game\)' -Quiet -ErrorAction SilentlyContinue) {
            Note 'ok   gamebench: a mod with only gamex86.dll runs it through bridge32 by default'
        } else { Fail "gamebench: a mod with only gamex86.dll didn't run it through bridge32 (exit $code) $(LogProblems $tag)" }
        Remove-Item $modDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# ------------------------------------------------------------------ bench
if ($Steps -contains 'bench') {
    Note '== bench'
    $bdemos = @('demo1')
    if (Test-Path (Join-Path $New 'baseq2\demos\stress.dm2')) { $bdemos += 'stress' }
    foreach ($d in @($New, $Old)) {
        $tagb = $bits[$d]
        foreach ($demo in $bdemos) {
            foreach ($ref in @('soft', 'gl', 'vk')) {
                for ($r = 1; $r -le $Runs; $r++) {
                    $tag = "bench-$tagb-$demo-$ref-$r"
                    $json = (Join-Path $res "$tag.json") -replace '\\', '/'
                    $code = Q2 $d $tag @('+set', 'test_background', '2', '+set', 'vid_ref', $ref, '+set', 'vid_fullscreen', '0',
                        '+set', 'vid_vsync', '0', '+set', 'vid_maxfps', '0', '+set', 's_initsound', '0',
                        '+set', 'sw_mode', '13', '+set', 'gl_mode', '13',
                        '+set', 'bench_out', $json, '+set', 'bench_demo', $demo, '+set', 'bench_quit', '1',
                        '+timedemo', '1', '+demomap', "$demo.dm2") 15
                    if (-not (Test-Path $json)) { Fail "$tag exit $code no result $(LogProblems $tag)"; continue }
                    $j = Get-Content $json -Raw | ConvertFrom-Json
                    $run = $j.runs | Select-Object -Last 1
                    Note ("     {0} {1:N1} fps, median {2} ms, p99 {3} ms" -f $tag, $run.fps, $run.median_ms, $run.p99_ms)
                    $j = $null; $run = $null
                }
            }
        }
    }
}

# ------------------------------------------------- renderer suite, hashes
$suite = Join-Path $here 'run-suite.ps1'
if ($Steps -contains 'suite') {
    Note '== suite (New, soft/gl/vk)'
    $out = Join-Path $res 'suite-new'
    $sargs = @{ TestDir = $New; GameDir = $GameDir; Out = $out; Ffmpeg = $Ffmpeg }
    if ($Demos.Count) { $sargs.Demos = $Demos }
    & $suite @sargs 2>&1 | Tee-Object -FilePath (Join-Path $res 'suite-new.txt') | Out-Host
    Note "     results in $out"
}
if ($Steps -contains 'hashes') {
    Note '== hashes (Old, soft/gl/vk, for every frame''s hash)'
    $out = Join-Path $res 'suite-old'
    $sargs = @{ TestDir = $Old; GameDir = $GameDir; Out = $out; Ffmpeg = $Ffmpeg; Video = 0; Port = 5810 }
    if ($Demos.Count) { $sargs.Demos = $Demos }
    & $suite @sargs 2>&1 | Tee-Object -FilePath (Join-Path $res 'suite-old.txt') | Out-Host
    # every renderer's frame hashes, New against Old
    $newDir = Join-Path $res 'suite-new'
    foreach ($f in Get-ChildItem $out -Filter '*.frames.csv') {
        $g = Join-Path $newDir $f.Name
        if (-not (Test-Path $g)) { Fail "hashes: $($f.Name) missing from the New run"; continue }
        $a = Get-Content $f.FullName | Where-Object { $_ -match '^\d' }
        $b = Get-Content $g | Where-Object { $_ -match '^\d' }
        $diff = 0; $first = -1
        for ($i = 0; $i -lt [Math]::Max($a.Count, $b.Count); $i++) {
            if ($a[$i] -ne $b[$i]) { $diff++; if ($first -lt 0) { $first = $i } }
        }
        if ($diff) { Fail ("hashes {0}: {1} of {2} frames differ, first at line {3}" -f $f.Name, $diff, $a.Count, $first) }
        else { Note ("ok   hashes {0}: all {1} frames identical" -f $f.Name, $a.Count) }
        $a = $null; $b = $null
    }
}

Note "finished $(Get-Date -Format s), $failed failure(s)"
$summary | Set-Content (Join-Path $res 'summary.txt')
$summary = $null
if ($failed) { exit 1 }
