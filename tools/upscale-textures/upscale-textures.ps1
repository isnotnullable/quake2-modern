<#
Make AI-upscaled versions of the Quake II textures from the ORIGINAL game
files only, for Video > world graphics and menu and HUD art
(r_upscaled / r_upscaled_pics).

  powershell -ExecutionPolicy Bypass -File upscale-textures.ps1 -Gui
  powershell -ExecutionPolicy Bypass -File upscale-textures.ps1 -GameDir G:\Games\q2modern -Pics

-Gui opens a window with every option below.  Preview there (or -Preview on
the command line) makes a handful of sample walls, skins and menu pics with
those settings, or with every value of one option (-Sweep Model,
-Sweep Sharpen, ...), and opens a page that shows them side by side with the
original, with zoom and a before/after slider.  Earlier previews stay on the
page to compare.  "Run full" (or running without -Gui/-Preview) makes them
all.

q2texprep (built with the game, next to quake2.exe) unpacks every wall
texture, model skin, sprite and sky from the pak files, Real-ESRGAN
(ncnn-vulkan build, any Vulkan GPU) upscales them 4x, and q2texprep finishes
them (original transparency, colour, lettering kept from the original,
contrast check, grain) and writes <GameDir>\<Mod>\upscaled\<original path>.png.
-Pics also does the menu, HUD and console pics, and makes a 16:9 console
background (pics/conback_wide.png) by having Stable Diffusion 1.5 inpainting
(stable-diffusion.cpp, Vulkan) paint the strips either side of the original;
that downloads about 4.3 GB (the model) on first use.  -NoWide skips it.

Options:
  -Model      realesrgan-x4plus (default), realesrgan-x4plus-anime,
              realesr-animevideov3, or lanczos (no AI, for comparison)
  -Scale      4 (default) or 2: files at 2x are a quarter of the size
  -Sharpen    0-2, unsharp mask on the AI surface (0 = off)
  -Grain      0-3, fine grain on walls and skins (default 1, 0 = off)
  -Text       safe (default): lettering from the original; ai: AI everywhere
  -NoRestore  skip the contrast check that brings back detail the AI lost
  -ConsoleSize desktop (default): the console background at your desktop's
              height; 4x: at 4x (1280x960); or a height such as 1440
Changing an option re-finishes everything from the kept AI outputs; a new
-Model upscales again (each model's outputs are kept apart).  Re-running
resumes where it stopped.

Real-ESRGAN is downloaded into tools\upscale-textures\bin on first run (or
reused from tools\upscale-cinematics\bin).  The outputs are derived from id
Software's data: keep them on your own machine, never commit or share them.
#>
param(
	[string]$GameDir = "",
	[string]$Mod = "baseq2",
	[switch]$Pics,
	[switch]$NoWide,
	[string]$Model = "realesrgan-x4plus",
	[int]$Scale = 4,
	[double]$Sharpen = 0,
	[double]$Grain = 1,
	[switch]$NoGrain,				# same as -Grain 0
	[string]$Text = "safe",
	[switch]$NoRestore,
	[string]$ConsoleSize = "desktop",
	[string]$WorkDir = "",
	[string]$Gpu = "auto",
	[int]$Tile = 0,				# 0 = auto; try 200 if the GPU runs out of memory
	[switch]$Gui,
	[switch]$Preview,
	[string]$Sweep = "",			# with -Preview: one preview per value of this option
	[string[]]$PreviewNames = @(),		# with -Preview: these pak paths instead of the default samples
	[switch]$PreviewReset			# start the preview page over instead of adding to it
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
if ($NoGrain) { $Grain = 0 }

$Common = Join-Path $PSScriptRoot "..\upscale-common\UpscaleUI.psm1"
if (($Gui -or $Preview) -and -not (Test-Path $Common)) { throw "$Common is missing: -Gui and -Preview need it" }
if (Test-Path $Common) { Import-Module $Common -Force }

# Windows PowerShell 5.1 can turn anything a native tool prints on stderr
# into a terminating error under "Stop"; run the tools with "Continue" and
# check $LASTEXITCODE instead
function Invoke-Native([scriptblock]$Block) {
	$saved = $ErrorActionPreference
	$ErrorActionPreference = "Continue"
	try { & $Block } finally { $ErrorActionPreference = $saved }
}

# the game folder: given, or the one this script sits in (tools\upscale-textures)
if (-not $GameDir) {
	$guess = Resolve-Path (Join-Path $PSScriptRoot "..\..") -ErrorAction SilentlyContinue
	if ($guess -and (Test-Path (Join-Path $guess "$Mod\pak0.pak"))) { $GameDir = $guess.Path }
	else { throw "-GameDir missing: give the folder with quake2.exe and $Mod\pak0.pak" }
}
$ModDir = Join-Path $GameDir $Mod
$OutDir = Join-Path $ModDir "upscaled"
if (-not $WorkDir) { $WorkDir = Join-Path $GameDir "upscale-textures-work\$Mod" }
$Bin = Join-Path $PSScriptRoot "bin"
New-Item -ItemType Directory -Force -Path $Bin, $WorkDir | Out-Null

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

# ---- options (the window, previews and full runs all use these) ----

$Defs = @(
	@{ Name = "Model"; Label = "AI model"; Type = "choice"; Group = "Upscale"; Default = "realesrgan-x4plus"
		Choices = @(
			@{ Value = "realesrgan-x4plus"; Label = "x4plus: most texture detail (default)" },
			@{ Value = "realesrgan-x4plus-anime"; Label = "x4plus-anime: flat, clean shading" },
			@{ Value = "realesr-animevideov3"; Label = "animevideov3: softer, fast" },
			@{ Value = "lanczos"; Label = "no AI (smooth scaling only), for comparison" })
		Help = "Real-ESRGAN model for the 4x upscale. Each model's results are kept, so switching back is quick." },
	@{ Name = "Scale"; Label = "File size"; Type = "choice"; Group = "Upscale"; Default = "4"
		Choices = @(@{ Value = "4"; Label = "4x (default)" }, @{ Value = "2"; Label = "2x: a quarter of the memory" })
		Help = "Size of the finished files. 2x is averaged down from the 4x result." },
	@{ Name = "Sharpen"; Label = "Sharpen"; Type = "number"; Group = "Finish"; Default = 0; Min = 0; Max = 2; Step = 0.25; Decimals = 2
		Help = "Unsharp mask on the AI surface, for a crisper look. Lettering is never sharpened. 0 = off." },
	@{ Name = "Grain"; Label = "Grain on walls and skins"; Type = "number"; Group = "Finish"; Default = 1; Min = 0; Max = 3; Step = 0.25; Decimals = 2
		Help = "Fine grain where the AI smoothed the original's away. 0 = off." },
	@{ Name = "Text"; Label = "Lettering"; Type = "choice"; Group = "Finish"; Default = "safe"
		Choices = @(@{ Value = "safe"; Label = "from the original, never misspelt (default)" }, @{ Value = "ai"; Label = "AI everywhere, for comparison" })
		Help = "Menu text, the console font, signs and other lettering on walls and skins." },
	@{ Name = "NoRestore"; Label = "Skip the contrast check"; Type = "switch"; Group = "Finish"; Default = $false
		Help = "Normally images where the AI lost most of the original's contrast get it back (or keep the original)." },
	@{ Name = "Pics"; Label = "Menu, HUD and console art too"; Type = "switch"; Group = "Menu art"; Default = $true; NoSweep = $true },
	@{ Name = "ConsoleSize"; Label = "Console background size"; Type = "text"; Group = "Menu art"; Default = "desktop"; NoSweep = $true
		Help = "desktop = your monitor's height (the console background fills the screen), 4x = 1280x960, or a height such as 1440." },
	@{ Name = "NoWide"; Label = "Skip the 16:9 console background"; Type = "switch"; Group = "Menu art"; Default = $false; NoSweep = $true
		Help = "The 16:9 version needs Stable Diffusion (4.3 GB download) and a few minutes of GPU time." }
)
$FinishOpts = @("Model", "Scale", "Sharpen", "Grain", "Text", "NoRestore")

function Get-CurrentValues {
	$v = @{}
	foreach ($d in $Defs) { $v[$d.Name] = (Get-Variable -Name $d.Name -Scope Script).Value }
	foreach ($k in @("Pics", "NoWide", "NoRestore")) { $v[$k] = [bool]$v[$k] }
	$v.Scale = [string]$v.Scale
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

function Get-DesktopHeight {
	try {
		# without this a scaled desktop (125%, 150%) reports its scaled size
		Add-Type -Namespace Q2Tex -Name Dpi -MemberDefinition '[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();' -ErrorAction SilentlyContinue
		[Q2Tex.Dpi]::SetProcessDPIAware() | Out-Null
		Add-Type -AssemblyName System.Windows.Forms
		$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
		if ($b.Height -gt 0) { return [int]$b.Height }
	} catch { }
	try {
		$vc = Get-CimInstance Win32_VideoController | Where-Object { $_.CurrentVerticalResolution } |
			Sort-Object CurrentVerticalResolution -Descending | Select-Object -First 1
		if ($vc) { return [int]$vc.CurrentVerticalResolution }
	} catch { }
	Write-Host "Could not read the desktop resolution; keeping the console background at 4x"
	return 0
}

# the console background's height: 0 = leave it at 4x
function Get-ConsoleHeight([hashtable]$c) {
	$s = [string]$c.ConsoleSize
	if ($s -eq "4x" -or $s -eq "") { return 0 }
	if ($s -eq "desktop") { $h = Get-DesktopHeight }
	elseif ($s -match '^\d+$') { $h = [int]$s }
	else { throw "-ConsoleSize must be desktop, 4x or a height in pixels" }
	# a whole multiple of the original's 240 lines (the software renderer
	# only takes those), at least the screen's height
	if ($h -le 960) { return 0 }
	return [int]([Math]::Ceiling($h / 240) * 240)
}

function Get-AiDir([string]$model) {
	# x4plus keeps the folder earlier versions of this script used
	if ($model -eq "realesrgan-x4plus") { return "out" } else { return "out-$model" }
}

# runs the AI (or smooth scaling) on every image of <work>\in without a result in <work>\<aidir>
function Invoke-Upscale([string]$work, [string]$model) {
	$in = Join-Path $work "in"; $up = Join-Path $work (Get-AiDir $model); $todo = Join-Path $work "todo"
	New-Item -ItemType Directory -Force -Path $up | Out-Null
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
		if ($model -eq "lanczos") {
			Write-Host "Smoothly scaling $pending images (no AI)"
			Invoke-Native { & $Prep smooth $todo $up }
			if ($LASTEXITCODE -ne 0) { throw "q2texprep smooth failed" }
		} else {
			Write-Host "Upscaling $pending images with $model"
			$re = Get-RealEsrgan
			$gpuArgs = @()
			if ($Gpu -ne "auto") { $gpuArgs += @("-g", $Gpu) }
			if ($Tile -gt 0) { $gpuArgs += @("-t", $Tile) }
			# model paths are resolved from the current directory unless given with -m
			Invoke-Native { & $re -i $todo -o $up -n $model -s 4 -f png -m (Join-Path (Split-Path $re) "models") @gpuArgs }
			if ($LASTEXITCODE -ne 0) { throw "realesrgan failed" }
		}
	}
	Remove-Item -Recurse -Force $todo
}

function Get-FinishArgs([hashtable]$c) {
	$inv = [Globalization.CultureInfo]::InvariantCulture
	$a = @("--ai-dir", (Get-AiDir $c.Model), "--scale", [string]$c.Scale, "--text", $c.Text)
	if ([double]$c.Grain -le 0) { $a += "--no-grain" } else { $a += @("--grain", ([double]$c.Grain).ToString($inv)) }
	if ([double]$c.Sharpen -gt 0) { $a += @("--sharpen", ([double]$c.Sharpen).ToString($inv)) }
	if ($c.NoRestore) { $a += "--no-restore" }
	return $a
}

function Get-Key([hashtable]$c) {
	return (($FinishOpts | ForEach-Object { "$_=$($c[$_])" }) -join ";")
}

# ---- preview: a handful of samples per option set ----

$DefaultSamples = @(
	"textures/e1u1/metal2_1.wal", "textures/e1u1/floor1_3.wal", "textures/e1u1/grnx2_3.wal",
	"textures/e1u1/crate1_1.wal", "textures/e1u1/kcsign4.wal",
	"models/monsters/soldier/skin.pcx", "models/weapons/v_rail/skin.pcx", "models/items/armor/body/skin.pcx",
	"pics/m_main_game.pcx", "pics/conchars.pcx", "pics/help.pcx", "pics/conback.pcx"
)

function Invoke-Preview([object[]]$sets) {
	$pdir = Join-Path $WorkDir "preview"
	$pw = Join-Path $pdir "work"
	$names = if ($PreviewNames.Count) { $PreviewNames } else { $DefaultSamples }

	# the samples' work folder: their lines of a full export's manifest
	$full = Join-Path $pdir "export"
	if (-not (Test-Path (Join-Path $full "manifest.txt"))) {
		Invoke-Native { & $Prep export $ModDir $full (Join-Path $pdir "none") --pics --redo }
		if ($LASTEXITCODE -ne 0) { throw "q2texprep export failed" }
	}
	New-Item -ItemType Directory -Force -Path (Join-Path $pw "in") | Out-Null
	Copy-Item -Force (Join-Path $full "gamedir.txt") $pw
	$lines = @(Get-Content (Join-Path $full "manifest.txt") | Where-Object { $names -contains ($_ -split ' ')[-1] })
	if (-not $lines.Count) { throw "none of the preview samples are in $ModDir" }
	Set-Content -Path (Join-Path $pw "manifest.txt") -Value $lines
	foreach ($l in $lines) {
		$n = ($l -split ' ')[-1]
		$f = ($n -replace '/', '~' -replace '\.[^.]+$', '') + ".png"
		Copy-Item -Force (Join-Path $full "in\$f") (Join-Path $pw "in\$f")
	}
	$orig = Join-Path $pdir "original"
	if (-not (Test-Path $orig)) {
		Invoke-Native { & $Prep originals $pw $orig }
		if ($LASTEXITCODE -ne 0) { throw "q2texprep originals failed" }
	}

	$pageSets = @(); $samples = @{}
	foreach ($l in $lines) {
		$p = $l -split ' '
		$n = $p[-1]
		$samples[$n] = @{ Id = $n; Name = $n; Kind = $p[0]; Source = (Join-Path $orig (($n -replace '\.[^.]+$', '') + ".png")); Results = @{} }
	}
	foreach ($c in $sets) {
		$id = (Get-Key $c) -replace '[^A-Za-z0-9.=-]+', '_'
		$sd = Join-Path $pdir "sets\$id"
		Write-Host "Preview: $(Format-UpscaleSummary ($Defs | Where-Object { $FinishOpts -contains $_.Name }) $c)"
		Invoke-Upscale $pw $c.Model
		if (-not (Test-Path $sd)) {
			$fa = Get-FinishArgs $c
			Invoke-Native { & $Prep finish $pw $sd @fa }
			if ($LASTEXITCODE -ne 0) { throw "q2texprep finish failed" }
			$cb = Join-Path $sd "pics\conback.png"
			$h = Get-ConsoleHeight $c
			if ($h -gt 0 -and (Test-Path $cb)) { Invoke-Native { & $Prep fit $cb $h } }
		}
		foreach ($n in $samples.Keys) {
			$r = Join-Path $sd (($n -replace '\.[^.]+$', '') + ".png")
			if (Test-Path $r) { $samples[$n].Results[$id] = $r }
		}
		$runOpts = $Defs | Where-Object { $_.Name -ne "Pics" }
		$args1 = Format-UpscaleArgs $runOpts $c
		$label = if ($Sweep -and $c.ContainsKey($Sweep)) {
			$d = $Defs | Where-Object { $_.Name -eq $Sweep }
			"$($d.Label): $($c[$Sweep])"
		} elseif ($args1) { $args1 } else { "default settings" }
		$cmd = "powershell -ExecutionPolicy Bypass -File `"$PSCommandPath`" -GameDir `"$GameDir`" -Pics"
		if ($args1) { $cmd += " $args1" }
		$pageSets += @{ Id = $id; Label = $label; Summary = (Format-UpscaleSummary ($Defs | Where-Object { $FinishOpts -contains $_.Name }) $c); Command = $cmd }
	}
	$order = @{ wall = 0; skin = 1; sprite = 2; sky = 3; pic = 4 }
	$page = Write-UpscalePreviewPage -Dir $pdir -Title "Quake II textures: AI upscale preview" -Sets $pageSets `
		-Samples @($samples.Values | Sort-Object { $order[$_.Kind] }, { $_.Id }) -Pixelated -Open -Reset:$PreviewReset
	Write-Host "Preview page: $page"
}

# ---- full run ----

function Invoke-Full([hashtable]$c) {
	$sw = [Diagnostics.Stopwatch]::StartNew()
	New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

	# a change of finish options re-finishes everything from the kept AI outputs
	$stamp = Join-Path $WorkDir "finish-options.txt"
	$key = (Get-Key $c) + ";Pics=$($c.Pics)"
	$redo = (Test-Path $stamp) -and ((Get-Content -Raw $stamp).Trim() -ne $key)

	# 1. unpack the originals (skips any that already have a result)
	$exportArgs = @("export", $ModDir, $WorkDir, $OutDir)
	if ($c.Pics) { $exportArgs += "--pics" }
	if ($redo) { $exportArgs += "--redo"; Write-Host "Options changed since the last run: finishing everything again" }
	Invoke-Native { & $Prep @exportArgs }
	if ($LASTEXITCODE -ne 0) { throw "q2texprep export failed" }

	# 2. upscale what is not done yet (resume)
	Invoke-Upscale $WorkDir $c.Model

	# 3. crop, put back transparency, finish, write <Mod>\upscaled\...
	$fa = Get-FinishArgs $c
	Invoke-Native { & $Prep finish $WorkDir $OutDir @fa }
	if ($LASTEXITCODE -ne 0) { throw "q2texprep finish failed (rerun to resume)" }
	Set-Content -Path $stamp -Value $key

	# 4. widescreen console background (with -Pics)
	$conback = Join-Path $OutDir "pics\conback.png"
	$wideOut = Join-Path $OutDir "pics\conback_wide.png"
	$h = Get-ConsoleHeight $c
	if ($c.Pics -and -not $c.NoWide -and (Test-Path $conback) -and ($redo -or -not (Test-Path $wideOut))) {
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
		$filled4png = Join-Path $filled4 "filled.png"
		# the painted strips only depend on the original: kept between runs
		if (-not (Test-Path $filled4png)) {
			Invoke-Native { & $Prep wide-prep $conback $canvas $mask }
			if ($LASTEXITCODE -ne 0) { throw "q2texprep wide-prep failed" }
			Invoke-Native { & $sd.FullName -M dgl --script (Join-Path $PSScriptRoot "outpaint.dgl") `
				--dgl-arg "weights=$sdModel" --dgl-arg "input_path=$canvas" --dgl-arg "mask_path=$mask" --dgl-arg "output_path=$filled" }
			if ($LASTEXITCODE -ne 0 -or -not (Test-Path $filled)) { throw "stable-diffusion.cpp failed" }
			# sharpen the painted strips to match the upscaled original
			New-Item -ItemType Directory -Force -Path $filled4 | Out-Null
			$re = Get-RealEsrgan
			Invoke-Native { & $re -i $filled -o $filled4png -n realesrgan-x4plus -s 4 -f png -m (Join-Path (Split-Path $re) "models") }
			if ($LASTEXITCODE -ne 0) { throw "realesrgan failed on the console background" }
		}
		Invoke-Native { & $Prep wide-finish $filled4png $conback $wideOut }
		if ($LASTEXITCODE -ne 0) { throw "q2texprep wide-finish failed" }
	}

	# 5. the console background at the desktop's height
	if ($c.Pics -and $h -gt 0) {
		foreach ($f in @($conback, $wideOut)) {
			if (Test-Path $f) {
				Invoke-Native { & $Prep fit $f $h }
				if ($LASTEXITCODE -ne 0) { throw "q2texprep fit failed on $f" }
			}
		}
	}

	Write-Host ("All done in {0:N0} s. In game: Video > world graphics / menu and HUD art: AI upscaled.  $WorkDir keeps the AI outputs for re-runs with other settings; delete it when you are happy." -f $sw.Elapsed.TotalSeconds)
}

# ---- main ----

$StateFile = Join-Path $PSScriptRoot "upscale-options.json"
if ($Gui) {
	$note = "Game: $GameDir`nPreview makes a few sample walls, skins and menu pics and opens them in your browser; Run full makes them all into $OutDir."
	while ($true) {
		$r = Show-UpscaleOptions -Title "Quake II textures: AI upscale" -Options $Defs -StateFile $StateFile -Note $note
		if (-not $r) { Write-Host "Cancelled."; exit 0 }
		Set-CurrentValues $r.Options
		$Sweep = $r.Sweep
		Test-Choice "Model" $Model; Test-Choice "Text" $Text; Test-Choice "Scale" ([string]$Scale)
		if ($r.Action -eq "preview") { Invoke-Preview $r.Sets; continue }
		Invoke-Full (Get-CurrentValues)
		break
	}
} else {
	Test-Choice "Model" $Model; Test-Choice "Text" $Text; Test-Choice "Scale" ([string]$Scale)
	if ($Preview) {
		if ($Sweep -and -not ($Defs | Where-Object { $_.Name -eq $Sweep })) { throw "-Sweep must name an option, e.g. Model, Sharpen, Grain" }
		Invoke-Preview @(Expand-UpscaleSweep $Defs (Get-CurrentValues) $(if ($Sweep) { $Sweep } else { $null }))
	} else {
		Invoke-Full (Get-CurrentValues)
	}
}
