<#
Make AI-upscaled versions of the Quake II textures from the ORIGINAL game
files only, for Video > world graphics and menu and HUD art
(r_upscaled / r_upscaled_pics).

  powershell -ExecutionPolicy Bypass -File upscale-textures.ps1 -GameDir G:\Games\q2modern

q2texprep (built with the game, next to quake2.exe) unpacks every wall
texture, model skin, sprite and sky from the pak files, Real-ESRGAN
(realesrgan-x4plus, ncnn-vulkan build, any Vulkan GPU) upscales them 4x, and
q2texprep puts back the original transparency and writes them to
<GameDir>\<Mod>\upscaled\<original path>.png.  -Pics also does the menu, HUD
and console pics, and makes a 16:9 console background (pics/conback_wide.png)
by having Stable Diffusion 1.5 inpainting (stable-diffusion.cpp, Vulkan)
paint the strips either side of the original; that downloads about 4.3 GB
(the model) on first use.  -NoWide skips it.  -NoGrain leaves out the fine
grain finish adds to walls and skins; -Grain 2.4 (default 1.6) sets how much.  Re-running resumes where it
stopped.

Real-ESRGAN is downloaded into tools\upscale-textures\bin on first run (or
reused from tools\upscale-cinematics\bin).  The outputs are derived from id
Software's data: keep them on your own machine, never commit or share them.
#>
param(
	[Parameter(Mandatory = $true)][string]$GameDir,
	[string]$Mod = "baseq2",
	[switch]$Pics,
	[switch]$NoWide,
	[switch]$NoGrain,
	[double]$Grain = 0,
	[string]$Model = "realesrgan-x4plus",
	[string]$WorkDir = "",
	[string]$Gpu = "auto",
	[int]$Tile = 0				# 0 = auto; try 200 if the GPU runs out of memory
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

# Windows PowerShell 5.1 can turn anything a native tool prints on stderr
# into a terminating error under "Stop"; run the tools with "Continue" and
# check $LASTEXITCODE instead
function Invoke-Native([scriptblock]$Block) {
	$saved = $ErrorActionPreference
	$ErrorActionPreference = "Continue"
	try { & $Block } finally { $ErrorActionPreference = $saved }
}

$ModDir = Join-Path $GameDir $Mod
$OutDir = Join-Path $ModDir "upscaled"
if (-not $WorkDir) { $WorkDir = Join-Path $GameDir "upscale-textures-work\$Mod" }
$Bin = Join-Path $PSScriptRoot "bin"
New-Item -ItemType Directory -Force -Path $Bin, $OutDir, $WorkDir | Out-Null

$Prep = @((Join-Path $GameDir "q2texprep.exe"), (Join-Path $Bin "q2texprep.exe")) |
	Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $Prep) { throw "q2texprep.exe not found: copy it from the build next to quake2.exe in $GameDir" }

function Get-RealEsrgan {
	foreach ($dir in @($Bin, (Join-Path $PSScriptRoot "..\upscale-cinematics\bin"))) {
		if (Test-Path $dir) {
			$found = Get-ChildItem -Path $dir -Recurse -Filter "realesrgan-ncnn-vulkan.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
			if ($found) { return $found.FullName }
		}
	}
	$url = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip"
	$zip = Join-Path $Bin ([IO.Path]::GetFileName($url))
	Write-Host "Downloading $url"
	Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
	Expand-Archive -Path $zip -DestinationPath $Bin -Force
	Remove-Item $zip
	$found = Get-ChildItem -Path $Bin -Recurse -Filter "realesrgan-ncnn-vulkan.exe" | Select-Object -First 1
	if (-not $found) { throw "realesrgan-ncnn-vulkan.exe not found in $url" }
	return $found.FullName
}
$RealEsrgan = Get-RealEsrgan
$sw = [Diagnostics.Stopwatch]::StartNew()

# 1. unpack the originals (skips any that already have a result)
$exportArgs = @("export", $ModDir, $WorkDir, $OutDir)
if ($Pics) { $exportArgs += "--pics" }
Invoke-Native { & $Prep @exportArgs }
if ($LASTEXITCODE -ne 0) { throw "q2texprep export failed" }

# 2. upscale what is not done yet (resume)
$in = Join-Path $WorkDir "in"; $up = Join-Path $WorkDir "out"; $todo = Join-Path $WorkDir "todo"
if (Test-Path $todo) { Remove-Item -Recurse -Force $todo }
New-Item -ItemType Directory -Force -Path $todo | Out-Null
$pending = 0
foreach ($f in Get-ChildItem $in -Filter *.png) {
	$done = Join-Path $up $f.Name
	if (-not ((Test-Path $done) -and (Get-Item $done).Length -gt 0)) {
		Copy-Item $f.FullName (Join-Path $todo $f.Name)
		$pending++
	}
}
if ($pending -gt 0) {
	Write-Host "Upscaling $pending images with $Model"
	$gpuArgs = @()
	if ($Gpu -ne "auto") { $gpuArgs += @("-g", $Gpu) }
	if ($Tile -gt 0) { $gpuArgs += @("-t", $Tile) }
	# model paths are resolved from the current directory unless given with -m
	Invoke-Native { & $RealEsrgan -i $todo -o $up -n $Model -s 4 -f png -m (Join-Path (Split-Path $RealEsrgan) "models") @gpuArgs }
	if ($LASTEXITCODE -ne 0) { throw "realesrgan failed" }
}
Remove-Item -Recurse -Force $todo

# 3. crop, put back transparency, write <Mod>\upscaled\...
$finishArgs = @("finish", $WorkDir, $OutDir)
if ($NoGrain) { $finishArgs += "--no-grain" }
elseif ($Grain -gt 0) { $finishArgs += @("--grain", $Grain.ToString([Globalization.CultureInfo]::InvariantCulture)) }
Invoke-Native { & $Prep @finishArgs }
if ($LASTEXITCODE -ne 0) { throw "q2texprep finish failed (rerun to resume)" }

# 4. widescreen console background (with -Pics)
$conback = Join-Path $OutDir "pics\conback.png"
$wideOut = Join-Path $OutDir "pics\conback_wide.png"
if ($Pics -and -not $NoWide -and (Test-Path $conback) -and -not (Test-Path $wideOut)) {
	$sdDir = Join-Path $Bin "sdcpp"
	$sd = Get-ChildItem -Path $sdDir -Recurse -Include "sd-cli.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
	if (-not $sd) {
		New-Item -ItemType Directory -Force -Path $sdDir | Out-Null
		$rel = Invoke-RestMethod -UseBasicParsing "https://api.github.com/repos/leejet/stable-diffusion.cpp/releases/latest"
		$asset = $rel.assets | Where-Object { $_.name -match "win" -and $_.name -match "vulkan" -and $_.name -match "x64" -and $_.name -like "*.zip" } | Select-Object -First 1
		if (-not $asset) { throw "no Windows Vulkan build in stable-diffusion.cpp release $($rel.tag_name)" }
		$zip = Join-Path $sdDir $asset.name
		Write-Host "Downloading $($asset.browser_download_url)"
		Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zip -UseBasicParsing
		Expand-Archive -Path $zip -DestinationPath $sdDir -Force
		Remove-Item $zip
		$sd = Get-ChildItem -Path $sdDir -Recurse -Include "sd-cli.exe" | Select-Object -First 1
		if (-not $sd) { throw "sd-cli.exe not found in $($asset.name)" }
	}
	$sdModel = Join-Path $Bin "sd-v1-5-inpainting.ckpt"
	if (-not (Test-Path $sdModel)) {
		$url = "https://huggingface.co/stable-diffusion-v1-5/stable-diffusion-inpainting/resolve/main/sd-v1-5-inpainting.ckpt"
		Write-Host "Downloading $url (about 4.3 GB)"
		Invoke-WebRequest -Uri $url -OutFile "$sdModel.part" -UseBasicParsing
		Move-Item -Force "$sdModel.part" $sdModel
	}
	$canvas = Join-Path $WorkDir "wide-canvas.png"; $mask = Join-Path $WorkDir "wide-mask.png"
	$filled = Join-Path $WorkDir "wide-filled.png"; $filled4 = Join-Path $WorkDir "wide-filled-4x"
	Invoke-Native { & $Prep wide-prep $conback $canvas $mask }
	if ($LASTEXITCODE -ne 0) { throw "q2texprep wide-prep failed" }
	Invoke-Native { & $sd.FullName -M dgl --script (Join-Path $PSScriptRoot "outpaint.dgl") `
		--dgl-arg "weights=$sdModel" --dgl-arg "input_path=$canvas" --dgl-arg "mask_path=$mask" --dgl-arg "output_path=$filled" }
	if ($LASTEXITCODE -ne 0 -or -not (Test-Path $filled)) { throw "stable-diffusion.cpp failed" }
	# sharpen the painted strips to match the upscaled original
	New-Item -ItemType Directory -Force -Path $filled4 | Out-Null
	Invoke-Native { & $RealEsrgan -i $filled -o (Join-Path $filled4 "filled.png") -n $Model -s 4 -f png -m (Join-Path (Split-Path $RealEsrgan) "models") }
	if ($LASTEXITCODE -ne 0) { throw "realesrgan failed on the console background" }
	Invoke-Native { & $Prep wide-finish (Join-Path $filled4 "filled.png") $conback $wideOut }
	if ($LASTEXITCODE -ne 0) { throw "q2texprep wide-finish failed" }
}

Write-Host ("All done in {0:N0} s. In game: Video (OpenGL) > world graphics: AI upscaled.  You can delete $WorkDir." -f $sw.Elapsed.TotalSeconds)
