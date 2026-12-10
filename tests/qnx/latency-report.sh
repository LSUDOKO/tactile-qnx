#!/bin/sh
# Run on the host while the QNX guest is up with Tactile running (see
# docs/codelab.md). Measures the driver's latency twice with the same
# gesture: once idle, once with every CPU busy below the driver's priority.
# Saves both stats readings to docs/evidence/qnx-latency.txt.
#
#   tests/qnx/latency-report.sh             # ssh root@localhost -p 2222
set -eu
cd "$(dirname "$0")/../.."
SSH="ssh -p ${TACTILE_SSH_PORT:-2222} ${TACTILE_SSH:-root@localhost}"
out=docs/evidence/qnx-latency.txt
mkdir -p docs/evidence

measure() {
    $SSH "echo reset > /dev/tactile/stats"
    python3 host/gesture.py circle --repeat "${TACTILE_REPEAT:-20}" > /dev/null
    echo "== $1"
    $SSH "cat /dev/tactile/stats"
}

{
    date -u "+measured %Y-%m-%d %H:%M UTC"
    measure "idle"
    $SSH "PATH=/data/tactile/bin:\$PATH load.sh start"
    sleep 2
    measure "every CPU busy at priority 10 (driver at 21)"
    $SSH "PATH=/data/tactile/bin:\$PATH load.sh stop"
} | tee "$out"
echo "latency-report: saved to $out"
