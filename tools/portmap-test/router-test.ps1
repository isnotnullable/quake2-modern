# Real-router check for qcommon/net_portmap.c (Windows PowerShell 5.1).
# Runs a dedicated server from a test folder that holds the quake2.exe to test
# (the game install itself is only read, as basedir), then asks the router for
# its UPnP mapping list through Windows' own UPnP client (HNetCfg.NATUPnP), a
# second, independent UPnP client.
#   .\router-test.ps1 -Install G:\Games\q2modern -Test G:\Games\q2modern\portmap-test
param([string]$Install = 'G:\Games\q2modern', [string]$Test = (Join-Path $Install 'portmap-test'),
      [int]$Port = 27950, [int]$Seconds = 20)
$ErrorActionPreference = 'Stop'
$main = $Install
$test = $Test
if (-not (Test-Path (Join-Path $test 'SDL3.dll'))) { Copy-Item (Join-Path $main 'SDL3.dll') $test }

function Get-Mappings {
    $nat = New-Object -ComObject HNetCfg.NATUPnP
    $col = $nat.StaticPortMappingCollection
    if ($null -eq $col) { return 'router list unavailable (UPnP off, or Windows UPnP discovery blocked)' }
    $col | Where-Object { $_.ExternalPort -eq $Port } |
        ForEach-Object { "{0} {1} -> {2}:{3} '{4}' enabled={5}" -f $_.Protocol, $_.ExternalPort, $_.InternalClient, $_.InternalPort, $_.Description, $_.Enabled }
}

"before: $(Get-Mappings)"
# The dedicated server stops on a hidden "Error getting # of console events"
# message box when its stdin is redirected, so no redirection: it runs hidden
# and appends its console to baseq2\qconsole.log (logfile 3), which is cut back
# to its old length afterwards.
$qlog = Join-Path $main 'baseq2\qconsole.log'
$before = if (Test-Path $qlog) { (Get-Item $qlog).Length } else { -1 }
$p = Start-Process -FilePath (Join-Path $test 'quake2.exe') -WorkingDirectory $test -PassThru -WindowStyle Hidden `
    -ArgumentList "+set basedir $main +set dedicated 1 +set logfile 3 +set port $Port +set deathmatch 1 +map q2dm1"
Start-Sleep -Seconds $Seconds
"while running: $(Get-Mappings)"
Stop-Process -Id $p.Id -Force    # a kill skips the clean removal; the lease (1 h) covers that
Start-Sleep -Milliseconds 500
$bytes = [IO.File]::ReadAllBytes($qlog)
$start = [Math]::Max($before, 0)
"server output:"
[Text.Encoding]::ASCII.GetString($bytes, $start, $bytes.Length - $start) -split "`n" |
    Select-String -Pattern 'join|router|port|UPnP|NAT'
if ($before -lt 0) { Remove-Item $qlog } else {
    $fs = [IO.File]::Open($qlog, 'Open', 'Write'); $fs.SetLength($before); $fs.Close() }
# take away what the kill left behind
$col = (New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection
if ($col -and ($col | Where-Object { $_.ExternalPort -eq $Port -and $_.Protocol -eq 'UDP' })) { $col.Remove($Port, 'UDP') | Out-Null; "leftover mapping removed" }
