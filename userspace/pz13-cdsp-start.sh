#!/bin/sh
# SPDX-License-Identifier: MIT
# First CDSP start once the ADSP runs (patch 36 leaves the CDSP auto_boot off: an early
# kernel start races the ADSP and asserts in sleep_statsi.c:537, docs/history.md).
set -eu
adsp=
cdsp=
for rp in /sys/class/remoteproc/remoteproc*; do
	name=$(cat "$rp/name")
	case "$name" in adsp) adsp=$rp;; cdsp) cdsp=$rp;; esac
done
[ -n "$adsp" ] && [ -n "$cdsp" ] || { echo "pz13-cdsp-start: remoteprocs not found" >&2; exit 1; }

# Share one deadline across both processors, inside the unit's 40s timeout.
started=no
for i in $(seq 0 300); do
	state=$(cat "$cdsp/state")
	case "$state" in
		running) echo "pz13-cdsp-start: cdsp running"; exit 0;;
		offline) ;;
		*) echo "pz13-cdsp-start: unexpected cdsp state $state" >&2; exit 1;;
	esac
	ready=$(cat "$adsp/state")
	[ "$i" -lt 300 ] || break
	if [ "$started" = no ] && [ "$ready" = running ]; then
		echo start > "$cdsp/state"
		started=yes
	fi
	sleep 0.1
done
echo "pz13-cdsp-start: timeout (adsp $ready, cdsp $state)" >&2
exit 1
