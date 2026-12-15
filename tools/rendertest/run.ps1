# Render-parity run on Windows: play demos with test_shots and collect the
# screenshots.  Runs hidden (test_background 2), so the PC stays usable.
#
#   .\run.ps1 -TestDir G:\Games\q2modern-rendertest -GameDir G:\Games\q2modern -Ref vk -Demos rt_dm1_fuse,rt_dm3_thresh
#
# TestDir holds this build (quake2.exe, ref_*.dll, SDL3.dll, baseq2\gamex86.dll)
# and baseq2\demos\<demo>.dm2.  The game data (pak files) is read from GameDir
# through "cddir"; nothing in GameDir is written (an empty config.cfg in
# TestDir\baseq2 keeps the player's settings out of the test as well).
# Shots land in TestDir\out\<demo>\<ref>_<sec>.tga.
param(
    [Parameter(Mandatory=$true)][string]$TestDir,
    [Parameter(Mandatory=$true)][string]$GameDir,
    [ValidateSet('soft','gl','vk')][string]$Ref = 'vk',
    [Parameter(Mandatory=$true)][string[]]$Demos,
    [int]$Interval = 30,
    [int]$Width = 1920,
    [int]$Height = 1080,
    [int]$TimeoutSeconds = 1800
)
$ErrorActionPreference = 'Stop'
$exe = Join-Path $TestDir 'quake2.exe'
$cfg = Join-Path $TestDir 'baseq2\config.cfg'
if (-not (Test-Path $cfg)) { New-Item -ItemType File -Path $cfg -Force | Out-Null }
$extra = @()
if ($Ref -eq 'soft') { $extra = @('+set', 'sw_texfilter', '1') }
foreach ($demo in $Demos) {
    Get-ChildItem -Path $TestDir -Recurse -Filter 'rt_*.tga' -ErrorAction SilentlyContinue |
        Where-Object { $_.DirectoryName -like '*scrnshot' } | Remove-Item -Force
    $qargs = @('+set', 'basedir', $TestDir, '+set', 'cddir', $GameDir,
        '+set', 'test_background', '2', '+set', 'test_shots', "$Interval", '+set', 'test_shotname', 'rt',
        '+set', 'vid_ref', $Ref, '+set', 'vid_fullscreen', '0', '+set', 'sw_mode', '-1', '+set', 'gl_mode', '-1',
        '+set', 'r_customwidth', "$Width", '+set', 'r_customheight', "$Height") + $extra + @('+demomap', "$demo.dm2")
    Write-Host "== $demo ($Ref)"
    $start = Get-Date
    $p = Start-Process -FilePath $exe -ArgumentList $qargs -WorkingDirectory $TestDir -PassThru
    if (-not $p.WaitForExit($TimeoutSeconds * 1000)) { $p.Kill(); Write-Host '   timed out' }
    Write-Host ("   {0:N0} s" -f ((Get-Date) - $start).TotalSeconds)
    $out = Join-Path $TestDir "out\$demo"
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $n = 0
    Get-ChildItem -Path $TestDir -Recurse -Filter 'rt_*.tga' |
        Where-Object { $_.DirectoryName -like '*scrnshot' } | ForEach-Object {
            Move-Item $_.FullName (Join-Path $out ("{0}_{1}" -f $Ref, $_.Name.Substring(3))) -Force
            $n++
        }
    Write-Host "   $n shots"
}
