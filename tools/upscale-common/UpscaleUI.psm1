<#
Shared options dialog and preview page for the upscale tools
(tools\upscale-cinematics, tools\upscale-textures).  Windows PowerShell 5.1
and PowerShell 7.

  Import-Module (Join-Path $PSScriptRoot "..\upscale-common\UpscaleUI.psm1") -Force

Option definitions are hashtables:

  @{ Name = "Model"; Label = "AI model"; Type = "choice"; Default = "realesr-animevideov3"
     Choices = @("realesr-animevideov3", @{ Value = "realesrgan-x4plus"; Label = "x4plus (sharper, slower)" })
     Group = "Upscale"; Help = "tooltip text" }
  Type: choice | number (Min, Max, Step, Decimals) | switch | text

Show-UpscaleOptions shows them in a dialog (one tab per Group), remembers the
last choices in a JSON file, and returns
  [pscustomobject]@{ Action = "preview" | "run"; Options = @{...}; Sweep = name or $null; Sets = @(@{...}) }
or $null when cancelled.  Sets is one option set, or one per value of the
option picked under "Compare in preview".

Write-UpscalePreviewPage keeps a manifest (preview.json) in a folder and
writes index.html there: every set previewed so far, side by side per sample,
with zoom, nearest-neighbour or smooth scaling, a before/after slider, and
the command line that runs the full job with that set.
#>

Set-StrictMode -Off

function Get-OptionChoiceList($def) {
	$list = @()
	foreach ($c in @($def.Choices)) {
		if ($c -is [hashtable]) { $list += [pscustomobject]@{ Value = [string]$c.Value; Label = [string]$c.Label } }
		else { $list += [pscustomobject]@{ Value = [string]$c; Label = [string]$c } }
	}
	return $list
}

function Get-UpscaleDefaults([object[]]$Options) {
	$v = @{}
	foreach ($d in $Options) { $v[$d.Name] = $d.Default }
	return $v
}

# values from a JSON state file, keeping only names and values that still fit
function Read-UpscaleState([object[]]$Options, [string]$StateFile) {
	$v = Get-UpscaleDefaults $Options
	$sweep = $null
	if ($StateFile -and (Test-Path $StateFile)) {
		try {
			$j = Get-Content -Raw $StateFile | ConvertFrom-Json
			foreach ($d in $Options) {
				$p = $j.values.PSObject.Properties[$d.Name]
				if (-not $p) { continue }
				switch ($d.Type) {
					"choice" { if ((Get-OptionChoiceList $d).Value -contains [string]$p.Value) { $v[$d.Name] = [string]$p.Value } }
					"number" { $v[$d.Name] = [double]$p.Value }
					"switch" { $v[$d.Name] = [bool]$p.Value }
					default { $v[$d.Name] = [string]$p.Value }
				}
			}
			if ($j.sweep) { $sweep = [string]$j.sweep }
		} catch { Write-Host "Ignoring unreadable $StateFile" }
	}
	return @{ Values = $v; Sweep = $sweep }
}

function Save-UpscaleState([hashtable]$Values, $Sweep, [string]$StateFile) {
	if (-not $StateFile) { return }
	@{ values = $Values; sweep = $Sweep } | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 $StateFile
}

# one option set, or one per value of the swept option
function Expand-UpscaleSweep([object[]]$Options, [hashtable]$Values, $Sweep) {
	$d = $Options | Where-Object { $_.Name -eq $Sweep } | Select-Object -First 1
	if (-not $d) { return @($Values.Clone()) }
	$vals = switch ($d.Type) {
		"choice" { (Get-OptionChoiceList $d).Value }
		"switch" { @($false, $true) }
		"number" {
			# a tool can give the values worth comparing
			if ($d.SweepValues) { @($d.SweepValues); break }
			$step = if ($d.Step) { [double]$d.Step } else { 1 }
			$c = [double]$Values[$d.Name]
			$dec = if ($null -ne $d.Decimals) { [int]$d.Decimals } else { 0 }
			# five steps around the current value, moved to stay inside Min..Max
			$lo = $c - 2 * $step
			if ($null -ne $d.Max -and $lo + 4 * $step -gt $d.Max) { $lo = $d.Max - 4 * $step }
			if ($null -ne $d.Min -and $lo -lt $d.Min) { $lo = $d.Min }
			0..4 | ForEach-Object { [Math]::Round($lo + $_ * $step, $dec) } |
				Where-Object { $null -eq $d.Max -or $_ -le $d.Max }
		}
		default { @($Values[$d.Name]) }
	}
	$sets = @()
	foreach ($x in $vals) { $s = $Values.Clone(); $s[$d.Name] = $x; $sets += $s }
	return $sets
}

# "Model x4plus, Sharpen 0.3": the options that differ from their defaults
function Format-UpscaleSummary([object[]]$Options, [hashtable]$Values) {
	$parts = @()
	foreach ($d in $Options) {
		$x = $Values[$d.Name]
		$shown = switch ($d.Type) {
			"choice" { ((Get-OptionChoiceList $d) | Where-Object { $_.Value -eq [string]$x } | Select-Object -First 1).Label }
			"switch" { if ($x) { "on" } else { "off" } }
			default { [string]$x }
		}
		$parts += "$($d.Label): $shown"
	}
	return ($parts -join " | ")
}

# PowerShell arguments that run a tool with these values: -Name value / -Switch
function Format-UpscaleArgs([object[]]$Options, [hashtable]$Values) {
	$a = @()
	foreach ($d in $Options) {
		$x = $Values[$d.Name]
		if ($d.Type -eq "switch") {
			if ([bool]$x -ne [bool]$d.Default) { $a += $(if ($x) { "-$($d.Name)" } else { "-$($d.Name):`$false" }) }
			continue
		}
		if ([string]$x -eq [string]$d.Default) { continue }
		$s = [string]$x
		if ($d.Type -eq "number") { $s = ([double]$x).ToString([Globalization.CultureInfo]::InvariantCulture) }
		elseif ($s -match '[\s''"`$;]' -or $s -eq "") { $s = "'" + ($s -replace "'", "''") + "'" }
		$a += "-$($d.Name) $s"
	}
	return ($a -join " ")
}

function Show-UpscaleOptions {
	param(
		[string]$Title = "Upscale options",
		[Parameter(Mandatory = $true)][object[]]$Options,
		[string]$StateFile = "",
		[string]$Note = "",
		[switch]$NoPreview
	)
	Add-Type -AssemblyName System.Windows.Forms, System.Drawing
	[System.Windows.Forms.Application]::EnableVisualStyles()
	$state = Read-UpscaleState $Options $StateFile

	$form = New-Object System.Windows.Forms.Form
	$form.Text = $Title
	$form.StartPosition = "CenterScreen"
	$form.AutoScaleMode = "Dpi"
	$form.Font = New-Object System.Drawing.Font("Segoe UI", 9)
	$form.ClientSize = New-Object System.Drawing.Size(640, 600)
	$form.MinimumSize = New-Object System.Drawing.Size(520, 360)
	$tip = New-Object System.Windows.Forms.ToolTip
	$tip.AutoPopDelay = 30000

	$groups = @()
	foreach ($d in $Options) { $g = if ($d.Group) { $d.Group } else { "Options" }; if ($groups -notcontains $g) { $groups += $g } }

	$tabs = New-Object System.Windows.Forms.TabControl
	$tabs.Dock = "Fill"
	$controls = @{}
	foreach ($g in $groups) {
		$page = New-Object System.Windows.Forms.TabPage
		$page.Text = $g
		$grid = New-Object System.Windows.Forms.TableLayoutPanel
		# the grid takes its own height and the tab scrolls only when it must
		$page.AutoScroll = $true
		$grid.Dock = "Top"; $grid.AutoSize = $true; $grid.AutoSizeMode = "GrowAndShrink"; $grid.ColumnCount = 2
		$grid.Padding = New-Object System.Windows.Forms.Padding(8)
		[void]$grid.ColumnStyles.Add((New-Object System.Windows.Forms.ColumnStyle("AutoSize")))
		[void]$grid.ColumnStyles.Add((New-Object System.Windows.Forms.ColumnStyle("Percent", 100)))
		$row = 0
		foreach ($d in ($Options | Where-Object { $(if ($_.Group) { $_.Group } else { "Options" }) -eq $g })) {
			$lab = New-Object System.Windows.Forms.Label
			$lab.Text = $d.Label; $lab.AutoSize = $true
			$lab.Anchor = "Left"; $lab.Margin = New-Object System.Windows.Forms.Padding(3, 7, 12, 3)
			$val = $state.Values[$d.Name]
			switch ($d.Type) {
				"choice" {
					$c = New-Object System.Windows.Forms.ComboBox
					$c.DropDownStyle = "DropDownList"; $c.Width = 330
					$list = Get-OptionChoiceList $d
					foreach ($o in $list) { [void]$c.Items.Add($o.Label) }
					$i = [array]::IndexOf([string[]]@($list.Value), [string]$val)
					$c.SelectedIndex = [Math]::Max(0, $i)
				}
				"number" {
					$c = New-Object System.Windows.Forms.NumericUpDown
					$c.DecimalPlaces = if ($null -ne $d.Decimals) { $d.Decimals } else { 0 }
					$c.Minimum = if ($null -ne $d.Min) { [decimal]$d.Min } else { [decimal]-1000000 }
					$c.Maximum = if ($null -ne $d.Max) { [decimal]$d.Max } else { [decimal]1000000 }
					$c.Increment = if ($d.Step) { [decimal]$d.Step } else { [decimal]1 }
					$c.Value = [decimal][Math]::Min([double]$c.Maximum, [Math]::Max([double]$c.Minimum, [double]$val))
					$c.Width = 100
				}
				"switch" {
					$c = New-Object System.Windows.Forms.CheckBox
					$c.Checked = [bool]$val; $c.AutoSize = $true
				}
				default {
					$c = New-Object System.Windows.Forms.TextBox
					$c.Text = [string]$val; $c.Width = 330
				}
			}
			$c.Anchor = "Left"
			if ($d.Help) { $tip.SetToolTip($lab, $d.Help); $tip.SetToolTip($c, $d.Help) }
			[void]$grid.RowStyles.Add((New-Object System.Windows.Forms.RowStyle("AutoSize")))
			$grid.Controls.Add($lab, 0, $row)
			$grid.Controls.Add($c, 1, $row)
			$controls[$d.Name] = $c
			$row++
			if ($d.Help) {
				# the explanation under the control, not only as a tooltip
				$h = New-Object System.Windows.Forms.Label
				$h.Text = $d.Help; $h.AutoSize = $true
				$h.MaximumSize = New-Object System.Drawing.Size(400, 0)
				$h.ForeColor = [System.Drawing.SystemColors]::GrayText
				$h.Margin = New-Object System.Windows.Forms.Padding(3, 0, 3, 8)
				[void]$grid.RowStyles.Add((New-Object System.Windows.Forms.RowStyle("AutoSize")))
				$grid.Controls.Add($h, 1, $row)
				$row++
			}
		}
		# an empty last row keeps the rows above packed at the top (a 100%
		# filler row made AutoScroll show a scrollbar for nothing)
		[void]$grid.RowStyles.Add((New-Object System.Windows.Forms.RowStyle("AutoSize")))
		$grid.RowCount = $row + 1
		$page.Controls.Add($grid)
		$tabs.TabPages.Add($page)
	}

	$bottom = New-Object System.Windows.Forms.TableLayoutPanel
	$bottom.Dock = "Bottom"; $bottom.AutoSize = $true; $bottom.ColumnCount = 1
	$bottom.Padding = New-Object System.Windows.Forms.Padding(8)
	if ($Note) {
		$n = New-Object System.Windows.Forms.Label
		$n.Text = $Note; $n.AutoSize = $true; $n.MaximumSize = New-Object System.Drawing.Size(590, 0)
		[void]$bottom.Controls.Add($n)
	}
	$sweepBox = $null
	if (-not $NoPreview) {
		$sw = New-Object System.Windows.Forms.FlowLayoutPanel
		$sw.AutoSize = $true; $sw.WrapContents = $false
		$sl = New-Object System.Windows.Forms.Label
		$sl.Text = "Compare in preview:"; $sl.AutoSize = $true
		$sl.Margin = New-Object System.Windows.Forms.Padding(3, 7, 6, 3)
		$sweepBox = New-Object System.Windows.Forms.ComboBox
		$sweepBox.DropDownStyle = "DropDownList"; $sweepBox.Width = 330
		$sweepNames = @($null)
		[void]$sweepBox.Items.Add("only the settings above")
		foreach ($d in $Options) {
			if ($d.Type -in @("choice", "switch", "number") -and -not $d.NoSweep) {
				$what = if ($d.Type -eq "number") { "5 steps of" } else { "every" }
				[void]$sweepBox.Items.Add("$what $($d.Label)")
				$sweepNames += $d.Name
			}
		}
		$sweepBox.SelectedIndex = [Math]::Max(0, [array]::IndexOf([object[]]$sweepNames, $state.Sweep))
		$tip.SetToolTip($sweepBox, "Make one preview per value of this option, everything else as set above")
		$sw.Controls.AddRange(@($sl, $sweepBox))
		[void]$bottom.Controls.Add($sw)
	}
	$buttons = New-Object System.Windows.Forms.FlowLayoutPanel
	$buttons.AutoSize = $true; $buttons.FlowDirection = "RightToLeft"; $buttons.Dock = "Fill"
	$mk = {
		param($text, $result)
		$b = New-Object System.Windows.Forms.Button
		$b.Text = $text; $b.AutoSize = $true; $b.Padding = New-Object System.Windows.Forms.Padding(6, 2, 6, 2)
		$b.DialogResult = $result
		$b
	}
	$cancel = & $mk "Cancel" ([System.Windows.Forms.DialogResult]::Cancel)
	$run = & $mk "Run full" ([System.Windows.Forms.DialogResult]::OK)
	$buttons.Controls.Add($cancel); $buttons.Controls.Add($run)
	if (-not $NoPreview) {
		$prev = & $mk "Preview" ([System.Windows.Forms.DialogResult]::Retry)
		$buttons.Controls.Add($prev)
		$form.AcceptButton = $prev
	} else { $form.AcceptButton = $run }
	$reset = & $mk "Defaults" ([System.Windows.Forms.DialogResult]::None)
	$reset.Add_Click({
		foreach ($d in $Options) {
			$c = $controls[$d.Name]
			switch ($d.Type) {
				"choice" { $c.SelectedIndex = [Math]::Max(0, [array]::IndexOf([string[]]@((Get-OptionChoiceList $d).Value), [string]$d.Default)) }
				"number" { $c.Value = [decimal]$d.Default }
				"switch" { $c.Checked = [bool]$d.Default }
				default { $c.Text = [string]$d.Default }
			}
		}
	})
	$buttons.Controls.Add($reset)
	$form.CancelButton = $cancel
	[void]$bottom.Controls.Add($buttons)

	$form.Controls.Add($tabs)
	$form.Controls.Add($bottom)
	$r = $form.ShowDialog()
	if ($r -ne [System.Windows.Forms.DialogResult]::OK -and $r -ne [System.Windows.Forms.DialogResult]::Retry) { $form.Dispose(); return $null }

	$v = @{}
	foreach ($d in $Options) {
		$c = $controls[$d.Name]
		$v[$d.Name] = switch ($d.Type) {
			"choice" { @((Get-OptionChoiceList $d).Value)[$c.SelectedIndex] }
			"number" { if ($c.DecimalPlaces -eq 0) { [int]$c.Value } else { [double]$c.Value } }
			"switch" { [bool]$c.Checked }
			default { [string]$c.Text }
		}
	}
	$sweep = if ($sweepBox) { $sweepNames[$sweepBox.SelectedIndex] } else { $null }
	$form.Dispose()
	Save-UpscaleState $v $sweep $StateFile
	$action = if ($r -eq [System.Windows.Forms.DialogResult]::Retry) { "preview" } else { "run" }
	$sets = if ($action -eq "preview") { @(Expand-UpscaleSweep $Options $v $sweep) } else { @($v) }
	return [pscustomobject]@{ Action = $action; Options = $v; Sweep = $sweep; Sets = @($sets) }
}

<#
Write-UpscalePreviewPage -Dir <preview folder> -Title <text> -Sets <array> -Samples <array> [-Pixelated] [-Open] [-Reset]

Sets: @{ Id = "unique"; Label = "short"; Summary = "all settings"; Command = "full-run command line" }
Samples: @{ Id = "unique"; Name = "shown"; Kind = "World texture"; Source = "path"; Results = @{ <set id> = "path" } }
  Paths may be absolute or relative to Dir; files outside Dir are copied into it.
  An .webm/.mp4/.ogv path is shown as a looping video instead of an image.
Each call merges into Dir\preview.json, so earlier previews stay on the page
for comparison; -Reset starts over.  Returns the path of index.html.
#>
function Write-UpscalePreviewPage {
	param(
		[Parameter(Mandatory = $true)][string]$Dir,
		[string]$Title = "Upscale preview",
		[object[]]$Sets = @(),
		[object[]]$Samples = @(),
		[switch]$Pixelated,
		[switch]$Open,
		[switch]$Reset
	)
	New-Item -ItemType Directory -Force -Path $Dir | Out-Null
	$Dir = (Resolve-Path $Dir).Path
	$manifest = Join-Path $Dir "preview.json"
	$m = @{ title = $Title; pixelated = [bool]$Pixelated; sets = @(); samples = @() }
	if (-not $Reset -and (Test-Path $manifest)) {
		try {
			$j = Get-Content -Raw $manifest | ConvertFrom-Json
			$m.sets = @($j.sets)
			$m.samples = @($j.samples)
		} catch { }
	}

	$rel = {
		param([string]$p)
		if (-not $p) { return $null }
		$full = if ([IO.Path]::IsPathRooted($p)) { $p } else { Join-Path $Dir $p }
		if (-not (Test-Path $full)) { return $null }
		$full = (Resolve-Path $full).Path
		if (-not $full.StartsWith($Dir + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
			$files = Join-Path $Dir "files"
			New-Item -ItemType Directory -Force -Path $files | Out-Null
			$md5 = [Security.Cryptography.MD5]::Create()
			$hash = -join ($md5.ComputeHash([Text.Encoding]::UTF8.GetBytes($full.ToLowerInvariant()))[0..3] | ForEach-Object { $_.ToString("x2") })
			$name = "$hash-$(Split-Path $full -Leaf)"
			Copy-Item -Force $full (Join-Path $files $name)
			$full = Join-Path $files $name
		}
		return ($full.Substring($Dir.Length + 1) -replace '\\', '/')
	}

	foreach ($s in $Sets) {
		$m.sets = @($m.sets | Where-Object { $_.id -ne $s.Id })
		$m.sets += [pscustomobject]@{ id = $s.Id; label = $s.Label; summary = $s.Summary; command = $s.Command; time = (Get-Date).ToString("yyyy-MM-dd HH:mm") }
	}
	foreach ($s in $Samples) {
		$old = $m.samples | Where-Object { $_.id -eq $s.Id } | Select-Object -First 1
		$res = @{}
		if ($old -and $old.results) { foreach ($p in $old.results.PSObject.Properties) { $res[$p.Name] = $p.Value } }
		foreach ($k in $s.Results.Keys) { $r = & $rel $s.Results[$k]; if ($r) { $res[$k] = $r } }
		$src = & $rel $s.Source
		if (-not $src -and $old) { $src = $old.source }
		$new = [pscustomobject]@{ id = $s.Id; name = $s.Name; kind = $s.Kind; source = $src; results = [pscustomobject]$res }
		# keep a sample's place on the page when it is previewed again
		$at = -1
		for ($i = 0; $i -lt $m.samples.Count; $i++) { if ($m.samples[$i].id -eq $s.Id) { $at = $i; break } }
		if ($at -ge 0) { $m.samples[$at] = $new } else { $m.samples += $new }
	}
	if ($PSBoundParameters.ContainsKey("Pixelated")) { $m.pixelated = [bool]$Pixelated }
	$m.title = $Title
	$json = $m | ConvertTo-Json -Depth 6 -Compress
	Set-Content -Encoding UTF8 $manifest $json

	$tpl = Get-Content -Raw (Join-Path $PSScriptRoot "preview.html")
	# keep "</script>" in names from ending the script block
	$html = $tpl.Replace("/*MANIFEST*/null", ($json -replace '</', '<\/'))
	$index = Join-Path $Dir "index.html"
	Set-Content -Encoding UTF8 $index $html
	if ($Open) {
		# explorer hands the page to the default browser and returns at once;
		# Start-Process on the .html itself could wait on the browser
		try {
			if ($env:OS -eq "Windows_NT") { Start-Process -FilePath "explorer.exe" -ArgumentList "`"$index`"" }
			else { Start-Process $index }
		} catch { Write-Host "Open $index in your browser" }
	}
	return $index
}

Export-ModuleMember -Function Show-UpscaleOptions, Write-UpscalePreviewPage, Expand-UpscaleSweep,
	Format-UpscaleSummary, Format-UpscaleArgs, Get-UpscaleDefaults, Read-UpscaleState, Save-UpscaleState
