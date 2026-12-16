# portmap-test

Tests the router port opening in [qcommon/net_portmap.c](../../qcommon/net_portmap.c)
without a router: the same code built into a small program (`harness.c`, with
stand-ins for the few engine functions it calls) talks to a pretend router
(`mock_router.py`) on 127.0.0.1.

    tools/portmap-test/run.sh

Needs gcc and python3 (Linux). It checks both what the game concludes and what
the router was asked for (the port, the PC's address, UDP, the lease, and that
the mapping is deleted at the end):

| case | the router | expected |
|---|---|---|
| ok | UPnP opens the port | OPEN, public address 203.0.113.7 |
| cgnat | UPnP opens it, but its own address is 100.64.1.2 | DOUBLENAT |
| refuse | UPnP error 606 | REFUSED |
| conflict | UPnP error 718 (another PC has the port) | CONFLICT |
| permanent | UPnP takes only lease 0 (error 725 otherwise) | OPEN, retried with lease 0 |
| chunked | WANPPPConnection, chunked HTTP replies | OPEN |
| natpmp | no UPnP; NAT-PMP opens it | OPEN, public address 198.51.100.9 |
| none | nothing answers | NOROUTER |

Then `ok` and `natpmp` again with the lease renewed every second
(`-DPM_RENEW=1`), checking the router sees the renewals.

The game finds the pretend router through two test cvars, `net_upnp_ssdp`
(where to send UPnP discovery) and `net_natpmp_gw` (the NAT-PMP gateway), which
the harness reads from the environment. The same cvars work in the game itself,
for trying it against `mock_router.py` by hand.

## On a real router (Windows)

`router-test.ps1` runs a dedicated server on UDP 27950 from a test folder that
holds the `quake2.exe` to test (with the game install as `basedir`), waits 20
seconds, and lists the router's mapping for that port through Windows' own
UPnP client, then stops the server and removes any leftover mapping:

    .\router-test.ps1 -Install G:\Games\q2modern -Test G:\Games\q2modern\portmap-test
