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
$log = Join-Path $test 'server-out.txt'
$p = Start-Process -FilePath (Join-Path $test 'quake2.exe') -WorkingDirectory $test -PassThru `
    -RedirectStandardOutput $log -RedirectStandardError "$log.err" `
    -ArgumentList "+set basedir $main +set dedicated 1 +set port $Port +set deathmatch 1 +map q2dm1"
Start-Sleep -Seconds $Seconds
"while running: $(Get-Mappings)"
Stop-Process -Id $p.Id -Force    # a kill skips the clean removal; the lease (1 h) covers that
"server output:"; Get-Content $log, "$log.err" -ErrorAction SilentlyContinue | Select-String -Pattern 'join|router|port|UPnP|NAT'
# take away what the kill left behind
$col = (New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection
if ($col -and ($col | Where-Object { $_.ExternalPort -eq $Port -and $_.Protocol -eq 'UDP' })) { $col.Remove($Port, 'UDP') | Out-Null; "leftover mapping removed" }
