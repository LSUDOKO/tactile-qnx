#!/bin/sh
# End-to-end check on QNX. Run on the host while the guest from
# host/run-qemu.sh is up (image from host/make-image.sh, or Tactile installed
# with target/install.sh and started with start-tactile.sh).
#
# It starts fingerpaint -v in the guest, plays six gestures through QEMU's
# QMP socket, and checks three things:
#   - the app received the right number of fingers for every gesture,
#   - every finger that went down was released,
#   - the driver delivered exactly as many frames as were sent.
# The result is saved to docs/evidence/qnx-verify-gestures.txt.
#
#   tests/qnx/verify-gestures.sh            # ssh root@localhost -p 2222
set -eu
cd "$(dirname "$0")/../.."
# the guest is a throwaway test VM on localhost whose host key changes with every image
SSH="ssh -p ${TACTILE_SSH_PORT:-2222} -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR ${TACTILE_SSH:-root@localhost}"
ENV='export PATH=/system/tactile/bin:/data/tactile/bin:$PATH;'
out=docs/evidence/qnx-verify-gestures.txt
mkdir -p docs/evidence

$SSH "$ENV slay -f fingerpaint > /dev/null 2>&1; (fingerpaint -v > /tmp/verify-fp.log 2>&1 < /dev/null &); sleep 2; echo reset > /dev/tactile/stats"
count() { $SSH "grep -ac '^$1' /tmp/verify-fp.log || true"; }

want="1 3 2 2 10 1"     # fingers per gesture, in the order played
got=
prev=0
sent=0
for g in tap "swipe --fingers 3" pinch rotate "fingers --count 10" circle; do
    # shellcheck disable=SC2086
    n=$(python3 host/gesture.py $g | sed 's/.*: \([0-9]*\) frames.*/\1/')
    sent=$((sent + n))
    sleep 1
    now=$(count touch)
    got="$got$((now - prev)) "
    prev=$now
done
got=${got% }
releases=$(count release)
frames=$($SSH "sed -n 's/^frames *//p' /dev/tactile/stats")

{
    date -u "+checked %Y-%m-%d %H:%M UTC"
    $SSH "uname -a"
    echo "gestures: tap, 3-finger swipe, pinch, rotate, 10 fingers, circle"
    echo "fingers per gesture, as the Screen app saw them: $got   (expected: $want)"
    echo "fingers put down: $prev, released: $releases"
    echo "frames sent by the host: $sent, frames the driver delivered: $frames"
    echo
    $SSH "cat /dev/tactile/stats"
} | tee "$out"

if [ "$got" = "$want" ] && [ "$releases" = "$prev" ] && [ "$frames" = "$sent" ]; then
    echo "verify-gestures: PASS" | tee -a "$out"
else
    echo "verify-gestures: FAIL" | tee -a "$out"
    exit 1
fi
