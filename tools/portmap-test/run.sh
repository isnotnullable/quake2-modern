#!/bin/sh
# Tests qcommon/net_portmap.c against mock_router.py, one scenario at a time.
# Needs gcc and python3; run from anywhere: tools/portmap-test/run.sh
set -u
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/portmap-test
mkdir -p "$out"
gcc -O1 -g -fwrapv -fno-strict-aliasing -fno-delete-null-pointer-checks -Wall -Wno-unknown-pragmas -o "$out/harness" "$here/harness.c" \
    "$root/qcommon/net_portmap.c" "$root/game/q_shared.c" -lpthread -lm || exit 1
# the same with leases renewed every second, for the renewal scenario
gcc -O1 -g -fwrapv -fno-strict-aliasing -fno-delete-null-pointer-checks -Wall -Wno-unknown-pragmas -DPM_RENEW=1 -o "$out/harness-renew" "$here/harness.c" \
    "$root/qcommon/net_portmap.c" "$root/game/q_shared.c" -lpthread -lm || exit 1

export net_upnp_ssdp=127.0.0.1:19000 net_natpmp_gw=127.0.0.1:15351
fails=0
harness=harness hold=
check() {	# check <scenario> <expected state> <grep pattern that must be in the log>...
	scen=$1 expect=$2; shift 2
	log="$out/$scen.log"; : > "$log"
	python3 -I "$here/mock_router.py" "$scen" 19000 18080 15351 "$log" & pid=$!
	sleep 0.5
	"$out/$harness" "$scen" "$expect" $hold || fails=$((fails+1))
	kill $pid 2>/dev/null; wait $pid 2>/dev/null
	for pat in "$@"; do
		grep -q -- "$pat" "$log" || { echo "FAIL: $scen: no '$pat' in router log"; cat "$log"; fails=$((fails+1)); }
	done
}

check ok        OPEN      "ADD ext=27910 int=27910 client=127.0.0.1 proto=UDP lease=3600" GETIP "DELETE ext=27910 proto=UDP"
check cgnat     DOUBLENAT "ADD ext=27910" "DELETE ext=27910"
check refuse    REFUSED   "ADD ext=27910"
check conflict  CONFLICT  "ADD ext=27910"
check permanent OPEN      "lease=3600" "lease=0" "DELETE ext=27910"
check chunked   OPEN      "ADD ext=27910" GETIP "DELETE ext=27910"
check natpmp    OPEN      "PMP MAP int=27910 ext=27910 lease=3600" "PMP GETIP" "PMP MAP int=27910 ext=0 lease=0"
check none      NOROUTER

# renewal: with PM_RENEW at 1 s and the server up for 2.5 s, the router must
# see the mapping added at least twice (first time plus renewals) via UPnP
# and NAT-PMP, then deleted
harness=harness-renew hold=2500
check ok        OPEN      "DELETE ext=27910"
[ "$(grep -c '^ADD ext=27910' "$out/ok.log")" -ge 2 ] || { echo "FAIL: UPnP lease not renewed"; fails=$((fails+1)); }
check natpmp    OPEN      "PMP MAP int=27910 ext=0 lease=0"
[ "$(grep -c 'lease=3600' "$out/natpmp.log")" -ge 2 ] || { echo "FAIL: NAT-PMP lease not renewed"; fails=$((fails+1)); }

if [ $fails = 0 ]; then echo "portmap: all scenarios passed"; else echo "portmap: $fails failure(s)"; exit 1; fi
