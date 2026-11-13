#!/bin/sh
# SPDX-License-Identifier: MIT
# First CDSP start once the ADSP runs (patch 36 leaves the CDSP auto_boot off: an early
# kernel start races the ADSP and asserts in sleep_statsi.c:537, docs/history.md).
for rp in /sys/class/remoteproc/remoteproc*; do
	case "$(cat "$rp/name")" in adsp) adsp=$rp;; cdsp) cdsp=$rp;; esac
done
[ -n "$adsp" ] && [ -n "$cdsp" ] || { echo "pz13-cdsp-start: remoteprocs not found"; exit 1; }
[ "$(cat "$cdsp/state")" = offline ] || exit 0
for i in $(seq 300); do
	[ "$(cat "$adsp/state")" = running ] && break
	sleep 0.1
done
echo start > "$cdsp/state"
echo "pz13-cdsp-start: cdsp $(cat "$cdsp/state")"
