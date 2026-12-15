<#
Make AI-upscaled versions of the Quake II cinematics from the ORIGINAL .cin
files only (no remaster footage), for Options > cinematics > AI upscaled
(cin_mode 2).

  powershell -ExecutionPolicy Bypass -File upscale.ps1 -GameDir G:\Games\q2modern

Per video: ffmpeg unpacks the 320x240 14 fps frames and the audio, RIFE
doubles the frame rate to 28 fps, Real-ESRGAN (realesr-animevideov3) upscales
each frame 4x to 1280x960, and ffmpeg scales that (Lanczos) to the output
size and encodes Ogg Theora + Vorbis to <GameDir>\baseq2\video\ai\<name>.ogv.
Re-running resumes where it stopped.

Output size: -Resolution desktop (default) uses your primary monitor's
resolution, or give any WxH, e.g. -Resolution 2560x1440.  The video keeps its
4:3 shape and fits inside that size (desktop 2560x1440 gives 1920x1440);
-Stretch fills the size exactly instead.  Above 1280x960 the extra detail is
Lanczos, not AI.  Videos already made at another size are re-encoded from the
frames kept in the work folder, which takes a minute or two each.

Real-ESRGAN and RIFE (ncnn-vulkan builds, any Vulkan GPU) and ffmpeg are
downloaded into tools\upscale-cinematics\bin on first run.  The outputs are derived from id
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
	[string]$Gpu = "auto",
	[string]$Resolution = "desktop",	# "desktop" or WxH
	[switch]$Stretch			# fill WxH exactly instead of fitting 4:3 inside it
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
$enc = & $Ffmpeg -hide_banner -encoders 2>$null | Out-String
if ($enc -notmatch "libtheora" -or $enc -notmatch "libvorbis") {
	throw "$Ffmpeg has no libtheora/libvorbis encoder; put an ffmpeg.exe that has them in $Bin"
}

function Get-DesktopSize {
	try {
		# without this a scaled desktop (125%, 150%) reports its scaled size
		Add-Type -Namespace Q2 -Name Dpi -MemberDefinition '[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();' -ErrorAction SilentlyContinue
		[Q2.Dpi]::SetProcessDPIAware() | Out-Null
		Add-Type -AssemblyName System.Windows.Forms
		$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
		if ($b.Width -gt 0 -and $b.Height -gt 0) { return @($b.Width, $b.Height) }
	} catch { }
	try {
		$vc = Get-CimInstance Win32_VideoController | Where-Object { $_.CurrentVerticalResolution } |
			Sort-Object CurrentVerticalResolution -Descending | Select-Object -First 1
		if ($vc) { return @([int]$vc.CurrentHorizontalResolution, [int]$vc.CurrentVerticalResolution) }
	} catch { }
	Write-Host "Could not read the desktop resolution; using 1280x960"
	return @(1280, 960)
}

if ($Resolution -eq "desktop") {
	$size = Get-DesktopSize
	Write-Host ("Desktop: {0}x{1}" -f $size[0], $size[1])
} elseif ($Resolution -match '^\s*(\d+)\s*[xX*]\s*(\d+)\s*$') {
	$size = @([int]$Matches[1], [int]$Matches[2])
} else {
	throw "-Resolution must be 'desktop' or WxH, e.g. 2560x1440"
}
$OutW = $size[0]; $OutH = $size[1]
if (-not $Stretch) {
	# fit the 4:3 picture inside the target
	if ($OutW * 3 -ge $OutH * 4) { $OutW = [int][Math]::Round($OutH * 4 / 3) }
	else { $OutH = [int][Math]::Round($OutW * 3 / 4) }
}
$OutW -= $OutW % 2; $OutH -= $OutH % 2		# yuv420p needs even sizes
if ($OutW -lt 64 -or $OutH -lt 48) { throw "output size ${OutW}x${OutH} is too small" }
Write-Host "Output: ${OutW}x${OutH}"
$Ffprobe = Join-Path (Split-Path $Ffmpeg) "ffprobe.exe"

$gpuArgs = @()
if ($Gpu -ne "auto") { $gpuArgs = @("-g", $Gpu) }

if ($Names.Count -eq 0) {
	$Names = Get-ChildItem -Path $CinDir -Filter *.cin | ForEach-Object { $_.BaseName }
}

foreach ($n in $Names) {
	$out = Join-Path $OutDir "$n.ogv"
	if (Test-Path $out) {
		if (-not (Test-Path $Ffprobe)) { Write-Host "$n : done already"; continue }
		$ErrorActionPreference = "Continue"
		$have = (& $Ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of "csv=p=0:s=x" $out 2>$null | Out-String).Trim()
		$ErrorActionPreference = "Stop"
		if ($have -eq "${OutW}x${OutH}") { Write-Host "$n : done already"; continue }
		Write-Host "$n : is $have, re-making at ${OutW}x${OutH}"
	}
	$w = Join-Path $WorkDir $n
	$src = Join-Path $w "src"; $mid = Join-Path $w "interp"; $up = Join-Path $w "up"
	New-Item -ItemType Directory -Force -Path $src, $mid, $up | Out-Null
	$cin = Join-Path $CinDir "$n.cin"
	$wav = Join-Path $w "audio.wav"
	$sw = [Diagnostics.Stopwatch]::StartNew()
	Write-Host "== $n"

	if (-not (Test-Path $wav)) {
		# some .cin files have a few bytes of trailing junk: ffmpeg reports it, the frames are fine.
		# Windows PowerShell 5.1 turns native stderr into a terminating error
		# under "Stop", so relax it around these two calls.
		$ErrorActionPreference = "Continue"
		& $Ffmpeg -v error -y -i $cin -an (Join-Path $src "%06d.png") 2>$null
		# plain RIFF header, no metadata chunks
		& $Ffmpeg -v error -y -i $cin -vn -map_metadata -1 -fflags +bitexact -flags:a +bitexact -c:a pcm_s16le $wav 2>$null
		$ErrorActionPreference = "Stop"
		if (-not (Test-Path $wav)) { throw "audio extract failed on $n" }
	}
	$frames = (Get-ChildItem $src -Filter *.png).Count
	if ($frames -eq 0) { throw "frame extract failed on $n" }
	$fps = 14; $in = $src
	if ($Interp -eq 1) {
		if ((Get-ChildItem $mid -Filter *.png).Count -lt ($frames * 2)) {
			$ErrorActionPreference = "Continue"
			& $Rife -i $src -o $mid -m (Join-Path (Split-Path $Rife) $RifeModel) -n ($frames * 2) -f "%08d.png" @gpuArgs
			$ErrorActionPreference = "Stop"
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
		$ErrorActionPreference = "Continue"
		& $RealEsrgan -i $todo -o $up -n $Model -s 4 -f png -m (Join-Path (Split-Path $RealEsrgan) "models") @gpuArgs
		$ErrorActionPreference = "Stop"
		if ($LASTEXITCODE -ne 0) { throw "realesrgan failed on $n" }
		Get-ChildItem $todo | Move-Item -Destination $in
	}

	$tmp = Join-Path $OutDir "$n.tmp.ogv"
	$pattern = if ($Interp -eq 1) { "%08d.png" } else { "%06d.png" }
	# unchanged frames get no packet (the Ogg granule positions carry the
	# timing), which the game's player handles
	$ErrorActionPreference = "Continue"
	& $Ffmpeg -v error -y -framerate $fps -i (Join-Path $up $pattern) -i $wav `
		-vf "scale=${OutW}:${OutH}:flags=lanczos" `
		-c:v libtheora -q:v $Quality -pix_fmt yuv420p -c:a libvorbis -q:a 6 $tmp
	$ErrorActionPreference = "Stop"
	if ($LASTEXITCODE -ne 0) { throw "encode failed on $n" }
	Move-Item -Force $tmp $out
	Write-Host ("{0}: {1} ({2:N0} s)" -f $n, $out, $sw.Elapsed.TotalSeconds)
}
Write-Host "All done. In game: Options > cinematics > AI upscaled.  You can delete $WorkDir."
