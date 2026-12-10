#!/bin/sh
# Start touch on a QNX 8.0 QEMU guest: mtouch with Tactile, supervised by
# tactile-guard so a driver crash restarts it and the recovery time is logged.
#
#   start-tactile.sh            normal start
#   start-tactile.sh fault      crash-recovery demo: the driver crashes every 300 frames
#
# Screen must be running (mtouch waits for it). Files are expected where
# install.sh puts them (/data/tactile), or in the image built by
# host/make-image.sh (/system/tactile).
if [ -z "$PREFIX" ]; then
    PREFIX=/data/tactile
    [ -d $PREFIX ] || PREFIX=/system/tactile
fi
CONF=$PREFIX/etc/mtouch-tactile.conf
# mtouch loads libmtouch-virtio.so by name, so point the loader at our copy
export LD_LIBRARY_PATH=$PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
export PATH=$PREFIX/bin:$PATH
LOG=/tmp/tactile-guard.log

if [ "$1" = "fault" ]; then
    sed 's/options = /options = fault=300,/' $CONF > /tmp/mtouch-tactile-fault.conf
    CONF=/tmp/mtouch-tactile-fault.conf
    echo "fault demo: driver will crash every 300 frames; watch $LOG"
fi

# -d: mtouch puts itself in the background, so the guard follows the stats path
tactile-guard -d -w /dev/tactile/stats -l $LOG -- mtouch -r -c $CONF > /dev/null 2>&1 &
echo "tactile: mtouch started under tactile-guard (pid $!)"
sleep 1
cat /dev/tactile/stats 2>/dev/null || echo "tactile: /dev/tactile/stats not up yet; see $LOG and slog2info"
