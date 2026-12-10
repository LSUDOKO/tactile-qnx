#!/bin/sh
# Boot a QNX 8.0 x86_64 QEMU image with a virtio multitouch screen.
#
#   host/run-qemu.sh <image-dir>        image-dir is mkqnximage's output/ folder
#                                       (an IFS file and a disk image)
#   host/run-qemu.sh --dry-run <dir>    print the QEMU command only
#
# Then, from another terminal:
#   ssh -p 2222 root@localhost                      shell on the guest
#   host/gesture.py pinch                           scripted gestures over QMP
#
# Touch the QEMU window with a touchscreen, or use gesture.py: both reach the
# guest through virtio-multitouch-pci. Environment overrides:
#   TACTILE_DISPLAY   QEMU -display value     (default: sdl,gl=on, or gtk,gl=on)
#   TACTILE_GPU       graphics device         (default: virtio-vga-gl)
#   TACTILE_QMP       QMP socket path         (default: /tmp/tactile-qmp.sock)
#   TACTILE_SSH_PORT  host port for guest ssh (default: 2222)
#   TACTILE_SLOT      PCI slot for the touch device (default: 4; its INTx then
#                     lands on a line QNX's QEMU image delivers, see docs)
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
gpu=${TACTILE_GPU:-virtio-vga-gl}
slot=${TACTILE_SLOT:-4}

if [ -z "${TACTILE_DISPLAY:-}" ]; then
    if qemu-system-x86_64 -display help 2>/dev/null | grep -q '^sdl'; then
        TACTILE_DISPLAY=sdl,gl=on
    else
        TACTILE_DISPLAY=gtk,gl=on
    fi
fi
accel=tcg
[ -w /dev/kvm ] && accel=kvm

set -- qemu-system-x86_64 \
    -accel "$accel" -cpu max -smp 2 -m 2G \
    -kernel "$ifs" \
    -drive "file=$disk,format=$dfmt,if=ide" \
    -netdev "user,id=net0,hostfwd=tcp::$port-:22" -device virtio-net-pci,netdev=net0 \
    -device "$gpu" -display "$TACTILE_DISPLAY" \
    -device "virtio-multitouch-pci,addr=$slot,disable-legacy=on" \
    -device virtio-rng-pci \
    -qmp "unix:$qmp,server=on,wait=off" \
    -serial mon:stdio

if [ $dry -eq 1 ]; then
    echo "$@"
    exit 0
fi
if ! qemu-system-x86_64 -device help 2>/dev/null | grep -q "\"$gpu\""; then
    echo "run-qemu.sh: this QEMU has no $gpu device. On Arch: pacman -S qemu-hw-display-virtio-gpu qemu-hw-display-virtio-gpu-gl qemu-hw-display-virtio-vga qemu-hw-display-virtio-vga-gl qemu-ui-sdl qemu-ui-opengl" >&2
    echo "  qemu-ui-sdl qemu-ui-opengl; elsewhere install your distro's QEMU virtio-gpu/OpenGL packages." >&2
    echo "  Or set TACTILE_GPU=VGA TACTILE_DISPLAY=none for a headless run (no Screen output)." >&2
    exit 1
fi
for f in "$ifs" "$disk"; do
    [ -f "$f" ] || { echo "run-qemu.sh: $f not found (build an image with mkqnximage, see docs/codelab.md)" >&2; exit 1; }
done
rm -f "$qmp"
echo "tactile: QMP at $qmp, guest ssh at localhost:$port"
exec "$@"
