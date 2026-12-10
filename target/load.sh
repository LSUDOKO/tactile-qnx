#!/bin/sh
# Real-time demo: load every CPU with busy loops below the driver's priority,
# then compare the latency histogram in /dev/tactile/stats with and without it.
# The receive thread runs at priority 21; the hogs run at 10, so the
# scheduler always preempts them when a touch interrupt arrives.
#
#   load.sh start [N]   start N hogs (default: number of CPUs)
#   load.sh stop
PIDS=/tmp/tactile-load.pids
case "$1" in
start)
    : > $PIDS
    n=${2:-$(pidin info | sed -n 's/.*Processors: *\([0-9]*\).*/\1/p')}
    n=${n:-4}
    i=0
    while [ $i -lt $n ]; do
        on -p 10 sh -c 'while :; do :; done' &
        echo $! >> $PIDS
        i=$((i + 1))
    done
    echo "load: $n busy loops at priority 10"
    ;;
stop)
    [ -f $PIDS ] && kill $(cat $PIDS) 2>/dev/null
    rm -f $PIDS
    echo "load: stopped"
    ;;
*)
    echo "usage: $0 start [N] | stop"
    exit 2
    ;;
esac
