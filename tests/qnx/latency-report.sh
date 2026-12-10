#!/bin/sh
# Run on the host while the QNX guest is up with Tactile running (see
# docs/codelab.md). Measures the driver's latency twice with the same
# gesture: once idle, once with every CPU busy below the driver's priority.
# Saves both stats readings to docs/evidence/qnx-latency.txt.
#
#   tests/qnx/latency-report.sh             # ssh root@localhost -p 2222
set -eu
cd "$(dirname "$0")/../.."
# the guest is a throwaway test VM on localhost whose host key changes with every image
SSH="ssh -p ${TACTILE_SSH_PORT:-2222} -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR ${TACTILE_SSH:-root@localhost}"
out=docs/evidence/qnx-latency.txt
mkdir -p docs/evidence

measure() {
    $SSH "echo reset > /dev/tactile/stats"
    python3 host/gesture.py circle --steps 100 --repeat "${TACTILE_REPEAT:-5}" > /dev/null
    sleep 1
    echo "== $1"
    $SSH "cat /dev/tactile/stats"
}

{
    date -u "+measured %Y-%m-%d %H:%M UTC"
    $SSH "uname -a; pidin info | grep -c '^Processor[0-9]' | sed 's/$/ CPUs/'"
    measure "idle"
    # the busy loops keep running after ssh returns, so they must not hold its output open
    $SSH "PATH=/system/tactile/bin:/data/tactile/bin:\$PATH load.sh start > /dev/null 2>&1 < /dev/null"
    sleep 2
    measure "every CPU busy at priority 10 (driver thread at 21)"
    echo "== top, while loaded"
    $SSH "top -b -i 1 | grep -E 'CPU states| sh ' | tr -d '\033' | sed 's/\[K//g'"
    $SSH "PATH=/system/tactile/bin:/data/tactile/bin:\$PATH load.sh stop"
} | tee "$out"
echo "latency-report: saved to $out"
