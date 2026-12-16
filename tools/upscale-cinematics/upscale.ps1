<#
Make AI-upscaled versions of the Quake II cinematics from the ORIGINAL .cin
files only (no remaster footage), for Options > cinematics > AI upscaled
(cin_mode 2).

  powershell -ExecutionPolicy Bypass -File upscale.ps1 -Gui
  powershell -ExecutionPolicy Bypass -File upscale.ps1 -GameDir G:\Games\q2modern

-Gui opens a window with every option below.  Preview there (or -Preview on
the command line) upscales a few sample frames with those settings, or with
every value of one option (-Sweep Model, -Sweep Sharpen, ...), and opens a
page that shows them side by side with the original, with zoom and a
before/after slider.  Earlier previews stay on the page to compare.  "Run
full" (or running without -Gui/-Preview) makes all the videos.

Per video: ffmpeg unpacks the 320x240 14 fps frames and the audio, an
optional denoise removes the 8-bit palette dithering, RIFE doubles the frame
rate to 28 fps, Real-ESRGAN upscales each frame 4x to 1280x960, then ffmpeg
optionally debands, scales (Lanczos) to the output size, sharpens and adds
grain, and encodes Ogg Theora + Vorbis to <GameDir>\baseq2\video\ai\<name>.ogv.
Re-running resumes where it stopped, and changing only the output steps
(size, deband, sharpen, grain, quality) re-encodes from the kept frames.

Output size: -Resolution desktop (default) uses your primary monitor's
resolution, or give any WxH, e.g. -Resolution 2560x1440.  The video keeps its
4:3 shape and fits inside that size (desktop 2560x1440 gives 1920x1440);
-Stretch fills the size exactly instead.  Above 1280x960 the extra detail is
Lanczos, not AI.

Real-ESRGAN and RIFE (ncnn-vulkan builds, any Vulkan GPU) and ffmpeg are
downloaded into tools\upscale-cinematics\bin on first run.  The outputs are
derived from id Software's videos: keep them on your own machine, never
commit or share them.
#>
param(
	[string]$GameDir = "",
	[string[]]$Names = @(),
	[string]$Model = "realesr-animevideov3",	# realesrgan-x4plus, realesrgan-x4plus-anime, lanczos (no AI)
	[string]$Interp = "rife-v4.6",			# none (keep 14 fps), rife-v4, rife-anime
	[int]$Denoise = 0,				# 0-10, before upscaling
	[switch]$Deband,				# on unless -Deband:$false
	[double]$Sharpen = 0.25,			# 0-1, unsharp mask after scaling
	[int]$Grain = 0,				# 0-20, film grain at the output size
	[int]$Quality = 9,				# theora quality 0-10
	[string]$Resolution = "desktop",		# "desktop" or WxH
	[switch]$Stretch,				# fill WxH exactly instead of fitting 4:3 inside it
	[string]$WorkDir = "",
	[string]$Gpu = "auto",
	[switch]$Gui,
	[switch]$Preview,
	[string]$Sweep = "",				# with -Preview: one preview per value of this option
	[int]$PreviewFrames = 6,
	[double]$PreviewClip = 0,			# seconds of video per preview sample, 0 = stills only
	[switch]$PreviewReset				# start the preview page over instead of adding to it
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
Import-Module (Join-Path $PSScriptRoot "..\upscale-common\UpscaleUI.psm1") -Force

# Windows PowerShell 5.1 turns anything a native tool prints on stderr into a
# terminating error under "Stop"; run the tools under "Continue" and check
# $LASTEXITCODE instead
function Invoke-Native([scriptblock]$Block) {
	$saved = $ErrorActionPreference
	$ErrorActionPreference = "Continue"
	try { & $Block } finally { $ErrorActionPreference = $saved }
}

if (-not $PSBoundParameters.ContainsKey("Deband")) { $Deband = $true }
# old spelling: -Interp 1 / -Interp 0
if ($Interp -eq "1") { $Interp = "rife-v4.6" } elseif ($Interp -eq "0") { $Interp = "none" }

if (-not $GameDir) {
	# the usual place: <game>\tools\upscale-cinematics\upscale.ps1
	$guess = Split-Path (Split-Path $PSScriptRoot)
	if (Test-Path (Join-Path $guess "baseq2\video")) { $GameDir = $guess }
	else { throw "Give -GameDir, the folder that holds baseq2\video\*.cin" }
}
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
$Ffprobe = Join-Path (Split-Path $Ffmpeg) "ffprobe.exe"
$enc = Invoke-Native { & $Ffmpeg -hide_banner -encoders 2>$null | Out-String }
if ($enc -notmatch "libtheora" -or $enc -notmatch "libvorbis") {
	throw "$Ffmpeg has no libtheora/libvorbis encoder; put an ffmpeg.exe that has them in $Bin"
}
$gpuArgs = @()
if ($Gpu -ne "auto") { $gpuArgs = @("-g", $Gpu) }

# ---- options (the window, previews and full runs all use these) ----

$Defs = @(
	@{ Name = "Model"; Label = "AI model"; Type = "choice"; Group = "Upscale"; Default = "realesr-animevideov3"
		Choices = @(
			@{ Value = "realesr-animevideov3"; Label = "animevideov3: video model, stable from frame to frame" },
			@{ Value = "realesrgan-x4plus"; Label = "x4plus: more texture, some shimmer, ~10x slower" },
			@{ Value = "realesrgan-x4plus-anime"; Label = "x4plus-anime: flat, clean shading" },
			@{ Value = "lanczos"; Label = "no AI (Lanczos only), for comparison" })
		Help = "Real-ESRGAN model for the 4x upscale (320x240 to 1280x960)." },
	@{ Name = "Denoise"; Label = "Denoise before upscaling"; Type = "number"; Group = "Upscale"; Default = 0; Min = 0; Max = 10; Step = 1; SweepValues = @(0, 2, 4, 6, 10)
		Help = "Smooths the 8-bit palette dithering before the AI sees it (hqdn3d, spatial and temporal). 0 = off. Higher is cleaner but loses fine detail." },
	@{ Name = "Interp"; Label = "Frame interpolation"; Type = "choice"; Group = "Upscale"; Default = "rife-v4.6"
		Choices = @(
			@{ Value = "rife-v4.6"; Label = "RIFE v4.6, 14 to 28 fps" },
			@{ Value = "rife-v4"; Label = "RIFE v4, 14 to 28 fps" },
			@{ Value = "rife-anime"; Label = "RIFE anime, 14 to 28 fps" },
			@{ Value = "none"; Label = "none, keep the original 14 fps" })
		Help = "Shown only in preview clips (Preview clip length above 0)." },
	@{ Name = "Resolution"; Label = "Output size"; Type = "text"; Group = "Output"; Default = "desktop"
		Help = "desktop = your primary monitor's resolution, or WxH such as 2560x1440. The 4:3 picture fits inside it unless Stretch is on." },
	@{ Name = "Stretch"; Label = "Stretch to fill the size"; Type = "switch"; Group = "Output"; Default = $false
		Help = "Fill the output size exactly instead of keeping the 4:3 picture shape." },
	@{ Name = "Deband"; Label = "Deband"; Type = "switch"; Group = "Output"; Default = $true
		Help = "Smooths stepped colour gradients left by the 256-colour palette (dark backgrounds); edges stay sharp. On by default." },
	@{ Name = "Sharpen"; Label = "Sharpen"; Type = "number"; Group = "Output"; Default = 0.25; Min = 0; Max = 1; Step = 0.25; Decimals = 2; SweepValues = @(0, 0.25, 0.5, 0.75, 1)
		Help = "Unsharp mask at the output size. 0.25 (default) offsets the softening from deband; above 0.5 the old dithering comes back and 1 can halo. 0 = off." },
	@{ Name = "Grain"; Label = "Film grain"; Type = "number"; Group = "Output"; Default = 0; Min = 0; Max = 20; Step = 2; SweepValues = @(0, 4, 8, 12, 20)
		Help = "Fine moving grain at the output size, to hide the smooth plastic look AI upscales can have. 0 = off." },
	@{ Name = "Quality"; Label = "Theora quality"; Type = "number"; Group = "Output"; Default = 9; Min = 0; Max = 10; Step = 1; NoSweep = $true
		Help = "Video encoder quality, 10 = best. Bigger files at higher values." },
	@{ Name = "PreviewFrames"; Label = "Preview: sample frames"; Type = "number"; Group = "Preview"; Default = 6; Min = 1; Max = 30; Step = 1; NoSweep = $true
		Help = "How many still frames, spread across the videos, each preview upscales." },
	@{ Name = "PreviewClip"; Label = "Preview: clip length (seconds)"; Type = "number"; Group = "Preview"; Default = 0; Min = 0; Max = 10; Step = 0.5; Decimals = 1; NoSweep = $true
		Help = "Also make a short moving clip per sample, to judge flicker and interpolation. Slower; 0 = stills only." }
)
$PreviewOnly = @("PreviewFrames", "PreviewClip")

function Get-CurrentValues {
	$v = @{}
	foreach ($d in $Defs) { $v[$d.Name] = (Get-Variable -Name $d.Name -Scope Script).Value }
	$v.Stretch = [bool]$v.Stretch; $v.Deband = [bool]$v.Deband
	return $v
}
function Set-CurrentValues([hashtable]$v) {
	foreach ($k in $v.Keys) { Set-Variable -Name $k -Value $v[$k] -Scope Script }
}
function Test-Choice([string]$name, [string]$value) {
	$d = $Defs | Where-Object { $_.Name -eq $name }
	if (@($d.Choices | ForEach-Object { $_.Value }) -notcontains $value) {
		throw "-$name must be one of: $(($d.Choices | ForEach-Object { $_.Value }) -join ', ')"
	}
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

function Get-OutSize([hashtable]$c) {
	if ($c.Resolution -eq "desktop") {
		$size = Get-DesktopSize
	} elseif ($c.Resolution -match '^\s*(\d+)\s*[xX*]\s*(\d+)\s*$') {
		$size = @([int]$Matches[1], [int]$Matches[2])
	} else {
		throw "Output size must be 'desktop' or WxH, e.g. 2560x1440 (got '$($c.Resolution)')"
	}
	$w = $size[0]; $h = $size[1]
	if (-not $c.Stretch) {
		# fit the 4:3 picture inside the target
		if ($w * 3 -ge $h * 4) { $w = [int][Math]::Round($h * 4 / 3) }
		else { $h = [int][Math]::Round($w * 3 / 4) }
	}
	$w -= $w % 2; $h -= $h % 2		# yuv420p needs even sizes
	if ($w -lt 64 -or $h -lt 48) { throw "output size ${w}x${h} is too small" }
	return @($w, $h)
}

# ffmpeg filters after the AI: deband at 1280x960, scale, then sharpen and
# grain at the output size
function Get-PostFilter([hashtable]$c, [int]$w, [int]$h) {
	$f = @()
	if ($c.Deband) { $f += "deband=1thr=0.02:2thr=0.02:3thr=0.02:range=16:blur=1" }
	$f += "scale=${w}:${h}:flags=lanczos"
	# unsharp mask on luma, 5x5, amount up to 2: contrast adaptive sharpening
	# (cas) barely changed an AI upscale that is already crisp
	if ([double]$c.Sharpen -gt 0) { $f += "unsharp=luma_msize_x=5:luma_msize_y=5:luma_amount=" + (2 * [double]$c.Sharpen).ToString([Globalization.CultureInfo]::InvariantCulture) }
	if ([int]$c.Grain -gt 0) { $f += "noise=c0s=$([int]$c.Grain):c0f=t+u" }
	return ($f -join ",")
}

function Get-DenoiseFilter([int]$d) {
	# hqdn3d's own 4:3:6:4.5 ratios, scaled
	$ls = 0.6 * $d; $cs = 0.45 * $d; $lt = 0.9 * $d; $ct = 0.675 * $d
	$inv = [Globalization.CultureInfo]::InvariantCulture
	return "hqdn3d=" + (($ls, $cs, $lt, $ct | ForEach-Object { $_.ToString($inv) }) -join ":")
}

# ---- pipeline stages, each cached in the work folder ----

function Get-Source([string]$n) {
	$w = Join-Path $WorkDir $n
	$src = Join-Path $w "src"
	$wav = Join-Path $w "audio.wav"
	New-Item -ItemType Directory -Force -Path $src | Out-Null
	if (-not (Test-Path $wav) -or (Get-ChildItem $src -Filter *.png).Count -eq 0) {
		$cin = Join-Path $CinDir "$n.cin"
		# some .cin files have a few bytes of trailing junk: ffmpeg reports it, the frames are fine
		Invoke-Native { & $Ffmpeg -v error -y -i $cin -an (Join-Path $src "%06d.png") 2>$null }
		# plain RIFF header, no metadata chunks
		Invoke-Native { & $Ffmpeg -v error -y -i $cin -vn -map_metadata -1 -fflags +bitexact -flags:a +bitexact -c:a pcm_s16le $wav 2>$null }
		if (-not (Test-Path $wav)) { throw "audio extract failed on $n" }
	}
	$frames = (Get-ChildItem $src -Filter *.png).Count
	if ($frames -eq 0) { throw "frame extract failed on $n" }
	return @{ Dir = $w; Src = $src; Wav = $wav; Frames = $frames }
}

function Invoke-Denoise([string]$in, [string]$out, [string]$pattern, [int]$d) {
	$count = (Get-ChildItem $in -Filter *.png).Count
	New-Item -ItemType Directory -Force -Path $out | Out-Null
	if ((Get-ChildItem $out -Filter *.png).Count -ge $count) { return }
	Invoke-Native { & $Ffmpeg -v error -y -i (Join-Path $in $pattern) -vf (Get-DenoiseFilter $d) (Join-Path $out $pattern) 2>$null }
	if ((Get-ChildItem $out -Filter *.png).Count -lt $count) { throw "denoise failed in $in" }
}

function Invoke-Rife([string]$in, [string]$out, [string]$model) {
	$count = (Get-ChildItem $in -Filter *.png).Count
	New-Item -ItemType Directory -Force -Path $out | Out-Null
	if ((Get-ChildItem $out -Filter *.png).Count -ge $count * 2) { return }
	Invoke-Native { & $Rife -i $in -o $out -m (Join-Path (Split-Path $Rife) $model) -n ($count * 2) -f "%08d.png" @gpuArgs }
	if ($LASTEXITCODE -ne 0) { throw "rife failed in $in (run again: it usually goes through)" }
}

# upscale every png in $in into $up, skipping those done already
function Invoke-Upscale([string]$in, [string]$up, [string]$model) {
	New-Item -ItemType Directory -Force -Path $up | Out-Null
	$todo = Join-Path (Split-Path $up) "todo"
	if (Test-Path $todo) { Get-ChildItem $todo | Move-Item -Force -Destination $in; Remove-Item -Recurse -Force $todo }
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
		Invoke-Native { & $RealEsrgan -i $todo -o $up -n $model -s 4 -f png -m (Join-Path (Split-Path $RealEsrgan) "models") @gpuArgs }
		$code = $LASTEXITCODE
		Get-ChildItem $todo | Move-Item -Destination $in
		if ($code -ne 0) { throw "realesrgan failed in $in" }
	}
	Remove-Item -Recurse -Force $todo
}

# denoise -> interpolate -> upscale for one folder of frames; returns the
# folder to encode from, its file pattern and frame rate.  Folder names keep
# each combination's frames apart, so switching settings back costs nothing.
function Invoke-Frames([string]$w, [string]$src, [hashtable]$c, [bool]$interp) {
	$in = $src; $pattern = "%06d.png"; $fps = 14; $tag = ""
	if ([int]$c.Denoise -gt 0) {
		$tag = "-d$($c.Denoise)"
		$dn = Join-Path $w "src$tag"
		Invoke-Denoise $in $dn $pattern ([int]$c.Denoise)
		$in = $dn
	}
	if ($interp -and $c.Interp -ne "none") {
		$t = if ($c.Interp -eq "rife-v4.6") { "" } else { "-$($c.Interp)" }
		$tag = "$t$tag"
		$mid = Join-Path $w "interp$tag"
		Invoke-Rife $in $mid $c.Interp
		$in = $mid; $pattern = "%08d.png"; $fps = 28
	} else { $tag = "-14fps$tag" }
	if ($c.Model -eq "lanczos") { return @{ Dir = $in; Pattern = $pattern; Fps = $fps } }
	$m = if ($c.Model -eq "realesr-animevideov3") { "" } else { "-$($c.Model)" }
	# "up" alone is the default chain, as earlier versions named it
	$up = Join-Path $w "up$m$tag"
	Invoke-Upscale $in $up $c.Model
	return @{ Dir = $up; Pattern = $pattern; Fps = $fps }
}

# ---- previews ----

function Get-Hash([string]$s) {
	$md5 = [Security.Cryptography.MD5]::Create()
	return -join ($md5.ComputeHash([Text.Encoding]::UTF8.GetBytes($s))[0..5] | ForEach-Object { $_.ToString("x2") })
}
function Get-Key([hashtable]$c, [string[]]$names) {
	return Get-Hash (($names | ForEach-Object { "$_=$($c[$_])" }) -join ";")
}

function Get-Samples([string[]]$names, [int]$count) {
	$fractions = @(0.4, 0.7, 0.25, 0.55, 0.85, 0.15, 0.6, 0.33, 0.78, 0.48)
	$samples = @()
	for ($i = 0; $i -lt $count; $i++) {
		$n = $names[[int][Math]::Floor($i * $names.Count / [Math]::Max($count, $names.Count)) % $names.Count]
		if ($count -gt $names.Count) { $n = $names[$i % $names.Count] }
		$round = [int][Math]::Floor($i / $names.Count)
		$s = Get-Source $n
		$f = [int][Math]::Max(1, [Math]::Round($s.Frames * $fractions[($round + $i) % $fractions.Count]))
		$samples += @{ Name = $n; Frame = $f; Source = $s }
	}
	return $samples
}

function Invoke-Preview([object[]]$sets) {
	$names = if ($Names.Count) { $Names } else { @(Get-ChildItem -Path $CinDir -Filter *.cin | ForEach-Object { $_.BaseName }) }
	if (-not $names.Count) { throw "no .cin files in $CinDir" }
	$pdir = Join-Path $WorkDir "preview"
	$first = $sets[0]
	$samples = Get-Samples $names ([int]$first.PreviewFrames)
	$clip = [double]$first.PreviewClip
	$pageSets = @(); $pageSamples = @{}

	# 5-frame windows around each sample, so the temporal denoise sees motion
	$win = Join-Path $pdir "src"
	foreach ($s in $samples) {
		$id = "$($s.Name)-$($s.Frame)"
		$wd = Join-Path $win $id
		$sf = Join-Path $s.Source.Src ("{0:d6}.png" -f $s.Frame)
		if (-not (Test-Path (Join-Path $wd "000005.png"))) {
			New-Item -ItemType Directory -Force -Path $wd | Out-Null
			for ($k = 0; $k -lt 5; $k++) {
				$fi = [Math]::Min($s.Source.Frames, [Math]::Max(1, $s.Frame - 2 + $k))
				Copy-Item -Force (Join-Path $s.Source.Src ("{0:d6}.png" -f $fi)) (Join-Path $wd ("{0:d6}.png" -f ($k + 1)))
			}
		}
		$pageSamples[$id] = @{ Id = $id; Name = "$($s.Name) frame $($s.Frame)"; Kind = "Still"; Source = $sf; Results = @{} }
		if ($clip -gt 0) {
			$len = [int][Math]::Min($s.Source.Frames, [Math]::Max(2, [Math]::Round($clip * 14)))
			$start = [int][Math]::Max(1, [Math]::Min($s.Frame - [Math]::Floor($len / 2), $s.Source.Frames - $len + 1))
			$cd = Join-Path $win "$id-clip$len"
			if (-not (Test-Path (Join-Path $cd ("{0:d6}.png" -f $len)))) {
				New-Item -ItemType Directory -Force -Path $cd | Out-Null
				for ($k = 0; $k -lt $len; $k++) {
					Copy-Item -Force (Join-Path $s.Source.Src ("{0:d6}.png" -f ($start + $k))) (Join-Path $cd ("{0:d6}.png" -f ($k + 1)))
				}
			}
			# beside the frame folder, not in it: RIFE reads every file in its input folder
			$srcClip = Join-Path $win "$id-clip$len-original.webm"
			if (-not (Test-Path $srcClip)) {
				Invoke-Native { & $Ffmpeg -v error -y -framerate 14 -i (Join-Path $cd "%06d.png") -c:v libvpx-vp9 -lossless 1 -pix_fmt yuv444p $srcClip 2>$null }
			}
			$pageSamples["$id-clip"] = @{ Id = "$id-clip"; Name = "$($s.Name) from frame $start, $len frames"; Kind = "Clip"; Source = $srcClip; Results = @{}; ClipDir = $cd }
		}
	}

	foreach ($c in $sets) {
		$size = Get-OutSize $c
		$post = Get-PostFilter $c $size[0] $size[1]
		$setId = Get-Key $c @("Model", "Denoise", "Interp", "Deband", "Sharpen", "Grain", "Quality") + "-$($size[0])x$($size[1])"
		$sd = Join-Path $pdir "sets\$setId"
		New-Item -ItemType Directory -Force -Path $sd | Out-Null
		Write-Host "Preview: $(Format-UpscaleSummary ($Defs | Where-Object { $PreviewOnly -notcontains $_.Name }) $c)"
		foreach ($s in $samples) {
			$id = "$($s.Name)-$($s.Frame)"
			$fr = Invoke-Frames (Join-Path $win $id) (Join-Path $win $id) $c $false
			$out = Join-Path $sd "$id.png"
			if (-not (Test-Path $out)) {
				$inFrame = Join-Path $fr.Dir "000003.png"
				Invoke-Native { & $Ffmpeg -v error -y -i $inFrame -vf $post -frames:v 1 $out }
				if (-not (Test-Path $out)) { throw "ffmpeg could not make $out" }
			}
			$pageSamples[$id].Results[$setId] = $out
			if ($clip -gt 0) {
				$cs = $pageSamples["$id-clip"]
				$fr = Invoke-Frames $cs.ClipDir $cs.ClipDir $c $true
				$cout = Join-Path $sd "$id-clip.webm"
				if (-not (Test-Path $cout)) {
					Invoke-Native { & $Ffmpeg -v error -y -framerate $fr.Fps -i (Join-Path $fr.Dir $fr.Pattern) -vf $post `
						-c:v libvpx-vp9 -crf 16 -b:v 0 -row-mt 1 -deadline good -cpu-used 4 $cout }
					if (-not (Test-Path $cout)) { throw "ffmpeg could not make $cout" }
				}
				$cs.Results[$setId] = $cout
			}
		}
		$runOpts = $Defs | Where-Object { $PreviewOnly -notcontains $_.Name }
		$args1 = Format-UpscaleArgs $runOpts $c
		# the same settings always get the same label, whichever sweep made them
		$label = if ($args1) { $args1 } else { "default settings" }
		$cmd = "powershell -ExecutionPolicy Bypass -File `"$PSCommandPath`" -GameDir `"$GameDir`""
		if ($args1) { $cmd += " $args1" }
		$pageSets += @{ Id = $setId; Label = $label; Summary = (Format-UpscaleSummary $runOpts $c) + " | $($size[0])x$($size[1])"; Command = $cmd }
	}
	$page = Write-UpscalePreviewPage -Dir $pdir -Title "Quake II cinematics: AI upscale preview" -Sets $pageSets -Samples @($pageSamples.Values | Sort-Object { $_.Kind -eq "Clip" }, { $_.Id }) -Open -Reset:$PreviewReset
	Write-Host "Preview page: $page"
}

# ---- full run ----

function Invoke-Full([hashtable]$c) {
	$size = Get-OutSize $c
	$OutW = $size[0]; $OutH = $size[1]
	$post = Get-PostFilter $c $OutW $OutH
	$key = Get-Key $c @("Model", "Denoise", "Interp", "Deband", "Sharpen", "Grain", "Quality", "Resolution", "Stretch")
	Write-Host "Output: ${OutW}x${OutH}, $(Format-UpscaleSummary ($Defs | Where-Object { $PreviewOnly -notcontains $_.Name }) $c)"
	$names = if ($Names.Count) { $Names } else { @(Get-ChildItem -Path $CinDir -Filter *.cin | ForEach-Object { $_.BaseName }) }
	foreach ($n in $names) {
		$out = Join-Path $OutDir "$n.ogv"
		$stamp = Join-Path $WorkDir "$n\made-with.txt"
		if (Test-Path $out) {
			# made with these settings already?  Videos from before the
			# settings were recorded count as done when their size matches
			$same = $false
			if (Test-Path $stamp) { $same = ((Get-Content -Raw $stamp).Trim() -eq "$key ${OutW}x${OutH}") }
			elseif ($c.Model -eq "realesr-animevideov3" -and $c.Interp -eq "rife-v4.6" -and -not $c.Denoise -and -not $c.Deband -and -not $c.Sharpen -and -not $c.Grain -and $c.Quality -eq 9 -and (Test-Path $Ffprobe)) {
				$have = Invoke-Native { (& $Ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of "csv=p=0:s=x" $out 2>$null | Out-String).Trim() }
				$same = ($have -eq "${OutW}x${OutH}")
			}
			if ($same) { Write-Host "$n : done already"; continue }
			Write-Host "$n : made with other settings, re-making"
		}
		$sw = [Diagnostics.Stopwatch]::StartNew()
		Write-Host "== $n"
		$s = Get-Source $n
		$fr = Invoke-Frames $s.Dir $s.Src $c $true
		$tmp = Join-Path $OutDir "$n.tmp.ogv"
		# unchanged frames get no packet (the Ogg granule positions carry the
		# timing), which the game's player handles
		Invoke-Native { & $Ffmpeg -v error -y -framerate $fr.Fps -i (Join-Path $fr.Dir $fr.Pattern) -i $s.Wav `
			-vf $post -c:v libtheora -q:v ([int]$c.Quality) -pix_fmt yuv420p -c:a libvorbis -q:a 6 $tmp }
		if ($LASTEXITCODE -ne 0) { throw "encode failed on $n" }
		Move-Item -Force $tmp $out
		Set-Content -Path $stamp -Value "$key ${OutW}x${OutH}"
		Write-Host ("{0}: {1} ({2:N0} s)" -f $n, $out, $sw.Elapsed.TotalSeconds)
	}
	Write-Host "All done. In game: Options > cinematics > AI upscaled.  $WorkDir keeps the frames for re-runs with other settings; delete it when you are happy."
}

# ---- main ----

$StateFile = Join-Path $PSScriptRoot "upscale-options.json"
if ($Gui) {
	$note = "Videos: $CinDir`nPreview makes a few sample frames and opens them in your browser; Run full makes every video into $OutDir."
	while ($true) {
		$r = Show-UpscaleOptions -Title "Quake II cinematics: AI upscale" -Options $Defs -StateFile $StateFile -Note $note
		if (-not $r) { Write-Host "Cancelled."; exit 0 }
		Set-CurrentValues $r.Options
		$Sweep = $r.Sweep
		Test-Choice "Model" $Model; Test-Choice "Interp" $Interp
		if ($r.Action -eq "preview") { Invoke-Preview $r.Sets; continue }
		Invoke-Full (Get-CurrentValues)
		break
	}
} else {
	Test-Choice "Model" $Model; Test-Choice "Interp" $Interp
	if ($Preview) {
		if ($Sweep -and -not ($Defs | Where-Object { $_.Name -eq $Sweep })) { throw "-Sweep must name an option, e.g. Model, Denoise, Sharpen, Grain" }
		Invoke-Preview @(Expand-UpscaleSweep $Defs (Get-CurrentValues) $(if ($Sweep) { $Sweep } else { $null }))
	} else {
		Invoke-Full (Get-CurrentValues)
	}
}
