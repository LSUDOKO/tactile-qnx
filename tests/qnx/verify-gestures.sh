#!/bin/sh
# Run on the host while the QNX guest from host/run-qemu.sh is up and Tactile
# is installed (see docs/codelab.md). Starts tactile-verify in the guest over
# ssh, plays known gestures through QMP, and checks the finger counts that
# mtouch reported. Saves the guest's output to docs/evidence/.
#
#   tests/qnx/verify-gestures.sh            # ssh root@localhost -p 2222
set -eu
cd "$(dirname "$0")/../.."
SSH="ssh -p ${TACTILE_SSH_PORT:-2222} ${TACTILE_SSH:-root@localhost}"
out=docs/evidence/qnx-verify-gestures.txt
mkdir -p docs/evidence

# guest: read mtouch events for 30 s while the host plays gestures
$SSH "PATH=/data/tactile/bin:\$PATH tactile-verify -t 30" > "$out" 2>&1 &
reader=$!
sleep 3
for g in tap "swipe --fingers 3" pinch rotate "fingers --count 10" circle; do
    # shellcheck disable=SC2086
    python3 host/gesture.py $g
    sleep 1
done
wait "$reader" || true
cat "$out"

# expected fingers per gesture, in the order played
want="1 3 2 2 10 1"
got=$(sed -n 's/^gesture: fingers=\([0-9]*\).*/\1/p' "$out" | tr '\n' ' ' | sed 's/ $//')
if [ "$got" = "$want" ]; then
    echo "verify-gestures: PASS (fingers per gesture: $got)"
else
    echo "verify-gestures: FAIL (want '$want', got '$got')"
    exit 1
fi
