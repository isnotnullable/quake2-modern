<#
Make AI-upscaled versions of the Quake II cinematics from the ORIGINAL .cin
files only (no remaster footage), for Options > cinematics > AI upscaled
(cin_mode 2).

  powershell -ExecutionPolicy Bypass -File upscale.ps1 -GameDir G:\Games\q2modern

Per video: ffmpeg unpacks the 320x240 14 fps frames and the audio, RIFE
doubles the frame rate to 28 fps, Real-ESRGAN (realesr-animevideov3) upscales
each frame 4x to 1280x960, and ogvenc (Xiph's encoder) writes Ogg Theora + Vorbis to
<GameDir>\baseq2\video\ai\<name>.ogv.  Re-running resumes where it stopped.

Real-ESRGAN and RIFE (ncnn-vulkan builds, any Vulkan GPU) and ffmpeg are
downloaded into tools\upscale-cinematics\bin on first run; ogvenc.exe has to
be built from tools\upscale-cinematics\ogvenc and put there.  The outputs are derived from id
Software's videos: keep them on your own machine, never commit or share them.
#>
param(
	[Parameter(Mandatory = $true)][string]$GameDir,
	[string[]]$Names = @(),
	[string]$Model = "realesr-animevideov3",
	[string]$RifeModel = "rife-v4.6",
	[int]$Interp = 1,			# 0 = keep 14 fps
	[int]$Quality = 9,			# theora quality 0-10
	[string]$WorkDir = "",
	[string]$Gpu = "auto"
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$CinDir = Join-Path $GameDir "baseq2\video"
$OutDir = Join-Path $CinDir "ai"
if (-not $WorkDir) { $WorkDir = Join-Path $GameDir "upscale-work" }
$Bin = Join-Path $PSScriptRoot "bin"
New-Item -ItemType Directory -Force -Path $Bin, $OutDir, $WorkDir | Out-Null

function Get-Tool([string]$exe, [string]$url) {
	$found = Get-ChildItem -Path $Bin -Recurse -Filter $exe -ErrorAction SilentlyContinue | Select-Object -First 1
	if ($found) { return $found.FullName }
	$zip = Join-Path $Bin ([IO.Path]::GetFileName($url))
	Write-Host "Downloading $url"
	Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
	Expand-Archive -Path $zip -DestinationPath $Bin -Force
	Remove-Item $zip
	$found = Get-ChildItem -Path $Bin -Recurse -Filter $exe | Select-Object -First 1
	if (-not $found) { throw "$exe not found in $url" }
	return $found.FullName
}

$RealEsrgan = Get-Tool "realesrgan-ncnn-vulkan.exe" "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip"
$Rife = Get-Tool "rife-ncnn-vulkan.exe" "https://github.com/nihui/rife-ncnn-vulkan/releases/download/20221029/rife-ncnn-vulkan-20221029-windows.zip"
$Ffmpeg = Get-Tool "ffmpeg.exe" "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip"
# ffmpeg's own Theora encoder drops frames, so encoding uses Xiph's reference
# encoder, built from tools\upscale-cinematics\ogvenc (CMakeLists.txt there)
$OgvEnc = Join-Path $Bin "ogvenc.exe"
if (-not (Test-Path $OgvEnc)) { throw "Build ogvenc.exe (tools\upscale-cinematics\ogvenc) and put it in $Bin" }

$gpuArgs = @()
if ($Gpu -ne "auto") { $gpuArgs = @("-g", $Gpu) }

if ($Names.Count -eq 0) {
	$Names = Get-ChildItem -Path $CinDir -Filter *.cin | ForEach-Object { $_.BaseName }
}

foreach ($n in $Names) {
	$out = Join-Path $OutDir "$n.ogv"
	if (Test-Path $out) { Write-Host "$n : done already"; continue }
	$w = Join-Path $WorkDir $n
	$src = Join-Path $w "src"; $mid = Join-Path $w "interp"; $up = Join-Path $w "up"
	New-Item -ItemType Directory -Force -Path $src, $mid, $up | Out-Null
	$cin = Join-Path $CinDir "$n.cin"
	$wav = Join-Path $w "audio.wav"
	$sw = [Diagnostics.Stopwatch]::StartNew()
	Write-Host "== $n"

	if (-not (Test-Path $wav)) {
		# some .cin files have a few bytes of trailing junk: ffmpeg reports it, the frames are fine
		& $Ffmpeg -v error -y -i $cin -an (Join-Path $src "%06d.png") 2>$null
		# plain RIFF header (no metadata chunks): ogvenc's wav reader is strict
		& $Ffmpeg -v error -y -i $cin -vn -map_metadata -1 -fflags +bitexact -flags:a +bitexact -c:a pcm_s16le $wav 2>$null
	}
	$frames = (Get-ChildItem $src -Filter *.png).Count
	$fps = 14; $in = $src
	if ($Interp -eq 1) {
		if ((Get-ChildItem $mid -Filter *.png).Count -lt ($frames * 2)) {
			& $Rife -i $src -o $mid -m (Join-Path (Split-Path $Rife) $RifeModel) -n ($frames * 2) -f "%08d.png" @gpuArgs
			if ($LASTEXITCODE -ne 0) { throw "rife failed on $n" }
		}
		$fps = 28; $in = $mid
	}

	# upscale only what is not done yet (resume)
	$todo = Join-Path $w "todo"
	if (Test-Path $todo) { Remove-Item -Recurse -Force $todo }
	New-Item -ItemType Directory -Force -Path $todo | Out-Null
	$pending = 0
	foreach ($f in Get-ChildItem $in -Filter *.png) {
		$done = Join-Path $up $f.Name
		if (-not ((Test-Path $done) -and (Get-Item $done).Length -gt 0)) {
			Move-Item $f.FullName (Join-Path $todo $f.Name)
			$pending++
		}
	}
	if ($pending -gt 0) {
		& $RealEsrgan -i $todo -o $up -n $Model -s 4 -f png -m (Join-Path (Split-Path $RealEsrgan) "models") @gpuArgs
		if ($LASTEXITCODE -ne 0) { throw "realesrgan failed on $n" }
		Get-ChildItem $todo | Move-Item -Destination $in
	}

	$tmp = Join-Path $OutDir "$n.tmp.ogv"
	$pattern = if ($Interp -eq 1) { "%08d.png" } else { "%06d.png" }
	# binary pipe through cmd: PowerShell 5's own pipeline would mangle it
	$cmd = '"{0}" -v error -framerate {1} -i "{2}" -pix_fmt yuv420p -f yuv4mpegpipe - | "{3}" -v {4} -a 6 -k 64 -o "{5}" "{6}" -' -f `
		$Ffmpeg, $fps, (Join-Path $up $pattern), $OgvEnc, $Quality, $tmp, $wav
	cmd /c $cmd
	if ($LASTEXITCODE -ne 0 -or -not (Test-Path $tmp)) { throw "encode failed on $n" }
	Move-Item -Force $tmp $out
	Write-Host ("{0}: {1} ({2:N0} s)" -f $n, $out, $sw.Elapsed.TotalSeconds)
}
Write-Host "All done. In game: Options > cinematics > AI upscaled.  You can delete $WorkDir."
