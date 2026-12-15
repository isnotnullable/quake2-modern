# Quake 2 modern benchmark: every renderer on the benchmark demos, one results
# file for this machine in benchmarks\, ready to commit to the repository.
#
#   Copy benchmark.ps1 and benchmark.bat next to quake2.exe and run
#   benchmark.bat (double-click is fine), or:
#   powershell -ExecutionPolicy Bypass -File benchmark.ps1 [-Demos demo1,stress]
#       [-Renderers soft,gl,vk] [-Upload]
#
# -Upload opens a pull request on GitHub that adds the results file to
# benchmarks\ (never a push to main). It needs a GitHub token, set up once:
# see "Uploading results" in tools/benchmark/README.md. The token is read from
# the environment variable Q2_BENCH_TOKEN, or from the GitHub CLI (gh) when
# it is installed and signed in. It is never written anywhere, never passed
# on a command line, and no password is ever asked for.
#
# Default demos: demo1, plus stress when baseq2\demos\stress.dm2 exists.
# Runs hidden (test_background 2) with vsync, the frame cap and sound off, at
# the resolution in your config; config.cfg is not changed. The file holds
# the CPU model and features, cores, RAM, OS version, GPU and driver,
# resolution, build, fps and every frame's time: no user name, computer name
# or paths. Works in Windows PowerShell 5.1.
param(
	[string[]]$Demos = @(),
	[string[]]$Renderers = @('soft', 'gl', 'vk'),
	[switch]$Upload
)
$Repo = 'isnotnullable/quake2-modern'
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
if (-not (Test-Path 'quake2.exe')) {
	Write-Host 'Put benchmark.ps1 in the folder with quake2.exe.'
	exit 1
}
if ($Demos.Count -eq 0) {
	$Demos = @('demo1')
	if (Test-Path 'baseq2\demos\stress.dm2') { $Demos += 'stress' }
}

# file name: date, CPU and GPU, letters and digits only
$cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name
$gpu = (Get-CimInstance Win32_VideoController |
	Where-Object { $_.Name -notmatch 'Basic|Remote|Virtual|Mirror' } |
	Select-Object -First 1).Name
$name = (Get-Date).ToUniversalTime().ToString('yyyy-MM-dd') + '-' + $cpu + '-' + $gpu
$name = $name -replace '\(R\)|\(TM\)|\bCPU\b|\bProcessor\b|with Radeon Graphics|\d+-Core', ''
$name = (($name -replace '[^A-Za-z0-9]+', '-').Trim('-')).ToLower()
New-Item -ItemType Directory -Force -Path 'benchmarks' | Out-Null
$out = "benchmarks\$name.json"
if (Test-Path $out) { Remove-Item $out }

function Get-RunCount {
	if (-not (Test-Path $out)) { return 0 }
	try { return @((Get-Content -Raw $out | ConvertFrom-Json).runs).Count } catch { return 0 }
}

$failed = @()
$runs = 0
foreach ($demo in $Demos) {
	foreach ($ref in $Renderers) {
		Write-Host "$demo on $ref ..."
		$qargs = @('+set', 'test_background', '2', '+set', 'vid_ref', $ref,
			'+set', 'sw_texfilter', '1', '+set', 'vid_vsync', '0', '+set', 'vid_maxfps', '0',
			'+set', 's_initsound', '0', '+set', 'bench_out', $out, '+set', 'bench_demo', $demo,
			'+set', 'bench_quit', '1', '+timedemo', '1', '+demomap', "$demo.dm2")
		$p = Start-Process -FilePath '.\quake2.exe' -ArgumentList $qargs -PassThru
		if (-not $p.WaitForExit(15 * 60 * 1000)) {
			Write-Host "  no result after 15 minutes; stopped"
			$p.Kill()
		}
		$before = $runs
		$runs = Get-RunCount
		if ($runs -le $before) {
			Write-Host "  failed: no result for $demo on $ref"
			$failed += "$demo/$ref"
		}
	}
}

function Get-BenchToken {
	if ($env:Q2_BENCH_TOKEN) { return $env:Q2_BENCH_TOKEN }
	if (Get-Command gh -ErrorAction SilentlyContinue) {
		try {
			$t = (& gh auth token 2>$null)
			if ($LASTEXITCODE -eq 0 -and $t) { return ([string]$t).Trim() }
		} catch { }
	}
	return $null
}

function Send-Results([string]$file, [string]$name) {
	$token = Get-BenchToken
	if (-not $token) {
		Write-Host 'Upload: no token. Set Q2_BENCH_TOKEN (see tools/benchmark/README.md) or sign in with gh.'
		return
	}
	[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
	$h = @{ Authorization = "Bearer $token"; Accept = 'application/vnd.github+json'; 'User-Agent' = 'q2modern-benchmark' }
	$api = "https://api.github.com/repos/$Repo"
	try {
		$main = Invoke-RestMethod -Headers $h -Uri "$api/git/ref/heads/main"
		$branch = "bench/$name-" + (Get-Date).ToUniversalTime().ToString('HHmmss')
		$body = @{ ref = "refs/heads/$branch"; sha = $main.object.sha } | ConvertTo-Json
		Invoke-RestMethod -Headers $h -Method Post -Uri "$api/git/refs" -Body $body | Out-Null
		$content = [Convert]::ToBase64String([IO.File]::ReadAllBytes((Resolve-Path $file)))
		$body = @{ message = "Benchmark results: $name"; content = $content; branch = $branch } | ConvertTo-Json
		Invoke-RestMethod -Headers $h -Method Put -Uri "$api/contents/benchmarks/$name.json" -Body $body | Out-Null
		$body = @{ title = "Benchmark results: $name"; head = $branch; base = 'main';
			body = "Results from tools/benchmark/benchmark.ps1. Run ``python tools/benchmark/charts.py`` after merging to update the charts." } | ConvertTo-Json
		$pr = Invoke-RestMethod -Headers $h -Method Post -Uri "$api/pulls" -Body $body
		Write-Host "Uploaded: $($pr.html_url)"
	} catch {
		Write-Host "Upload failed: $($_.Exception.Message)"
		Write-Host 'The results file is still here; you can add it by hand.'
	}
}

Write-Host ''
if ($Upload -and (Test-Path $out)) { Send-Results $out $name }
if (Test-Path $out) {
	Write-Host "Results: $PSScriptRoot\$out"
	Write-Host "Add it to the repository's benchmarks\ folder, then run"
	Write-Host '  python tools\benchmark\charts.py'
	Write-Host 'to update the charts in MODERN_CHANGES.md.'
} else {
	Write-Host 'No results were written; see baseq2\qconsole.log if logging is on.'
}
if ($failed.Count -gt 0) {
	Write-Host ('Failed runs: ' + ($failed -join ', '))
	exit 1
}
exit 0
