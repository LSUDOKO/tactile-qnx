#!/bin/sh
# Boot a QNX 8.0 x86_64 QEMU image with a virtio multitouch device.
#
#   host/run-qemu.sh <image-dir>        image-dir is the output/ folder of
#                                       host/make-image.sh (or of mkqnximage)
#   host/run-qemu.sh --dry-run <dir>    print the QEMU command only
#
# Then, from another terminal:
#   ssh -p 2222 root@localhost                      shell on the guest
#   host/gesture.py pinch                           scripted gestures over QMP
#   host/vncshot.py localhost:5900 screen.png       a picture of the QNX display
#   vncviewer localhost:5900                        the QNX display, live
#
# QEMU's own window is not used: QNX SDP 8.0 has no VirtIO display driver in
# the free licence's packages, so Screen runs on its virtual display inside the
# guest and QNX's VNC server (port 5900 in the guest) shows it.
#
# Environment overrides:
#   TACTILE_QMP       QMP socket path          (default: /tmp/tactile-qmp.sock)
#   TACTILE_SSH_PORT  host port for guest ssh  (default: 2222)
#   TACTILE_VNC_PORT  host port for guest VNC  (default: 5900)
#   TACTILE_SLOT      PCI slot for the touch device (default: 4)
#   TACTILE_MEM       guest memory              (default: 2G)
#   TACTILE_SNAPSHOT  1: never write the disk image (QEMU -snapshot), so
#                     several guests can boot the same image at once
#   TACTILE_GPU       add a QEMU display device, with TACTILE_DISPLAY as its
#                     -display value (for images that do have a display driver)
set -eu

dry=0
if [ "${1:-}" = "--dry-run" ]; then dry=1; shift; fi
dir=${1:?usage: run-qemu.sh [--dry-run] <image-dir>}
# mkqnximage names differ between releases: take the first match, or set
# TACTILE_IFS / TACTILE_DISK to the exact files.
first() { for f in "$@"; do [ -f "$f" ] && { echo "$f"; return; }; done; echo "$1"; }
ifs=${TACTILE_IFS:-$(first "$dir/ifs.bin" "$dir"/*.ifs "$dir"/*ifs*)}
disk=${TACTILE_DISK:-$(first "$dir/disk-qemu" "$dir"/disk-qemu* "$dir"/*.img "$dir"/*.qcow2 "$dir"/*.vmdk)}
case "$disk" in
*.qcow2) dfmt=qcow2 ;;
*.vmdk) dfmt=vmdk ;;
*) dfmt=raw ;;
esac
qmp=${TACTILE_QMP:-/tmp/tactile-qmp.sock}
port=${TACTILE_SSH_PORT:-2222}
vnc=${TACTILE_VNC_PORT:-5900}
slot=${TACTILE_SLOT:-4}
mem=${TACTILE_MEM:-2G}
accel=tcg
[ -w /dev/kvm ] && accel=kvm

set -- qemu-system-x86_64 \
    -accel "$accel" -cpu max -smp 2 -m "$mem" \
    -kernel "$ifs" \
    -drive "file=$disk,format=$dfmt,if=ide" \
    -netdev "user,id=net0,hostfwd=tcp::$port-:22,hostfwd=tcp::$vnc-:5900" -device virtio-net-pci,netdev=net0 \
    -device "virtio-multitouch-pci,addr=$slot,disable-legacy=on" \
    -device virtio-rng-pci \
    -qmp "unix:$qmp,server=on,wait=off" \
    -serial mon:stdio
[ "${TACTILE_SNAPSHOT:-0}" = 1 ] && set -- "$@" -snapshot
if [ -n "${TACTILE_GPU:-}" ]; then
    set -- "$@" -device "$TACTILE_GPU" -display "${TACTILE_DISPLAY:-sdl,gl=on}"
else
    set -- "$@" -display none
fi

if [ $dry -eq 1 ]; then
    echo "$@"
    exit 0
fi
if [ -n "${TACTILE_GPU:-}" ] && ! qemu-system-x86_64 -device help 2>/dev/null | grep -q "\"$TACTILE_GPU\""; then
    echo "run-qemu.sh: this QEMU has no $TACTILE_GPU device (unset TACTILE_GPU to run without one)" >&2
    exit 1
fi
for f in "$ifs" "$disk"; do
    [ -f "$f" ] || { echo "run-qemu.sh: $f not found (build an image with host/make-image.sh, see docs/codelab.md)" >&2; exit 1; }
done
rm -f "$qmp"
echo "tactile: QMP at $qmp, guest ssh at localhost:$port, QNX display (VNC) at localhost:$vnc"
exec "$@"
