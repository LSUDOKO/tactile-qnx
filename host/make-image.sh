#!/bin/sh
# Build a QNX 8.0 QEMU image with touch ready to use: Screen on its virtual
# display, QNX's VNC server to see it, the mtouch service, and Tactile,
# all started at boot.
#
#   source <sdp>/qnxsdp-env.sh
#   make                              # build Tactile first
#   host/make-image.sh [image-dir]    # default: ~/qnx-image
#   host/run-qemu.sh <image-dir>/output
#
# Why a virtual display: QNX SDP 8.0 has no VirtIO display driver in the free
# licence's package list, so mkqnximage --graphics=yes cannot be used on QEMU.
# Screen's software renderer needs no display hardware, and vncserv shows it.
#
# Needs these Software Center packages besides the base SDP:
#   "QNX SDP 8.0 Screen Device Input Utilities"   (the mtouch service)
set -eu
repo=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-$HOME/qnx-image}
arch=x86_64

[ -n "${QNX_TARGET:-}" ] || { echo "make-image.sh: source qnxsdp-env.sh first" >&2; exit 1; }
t=$QNX_TARGET/$arch
need() { [ -e "$t/$1" ] || { echo "make-image.sh: $1 not in the SDP; install \"$2\" with the Software Center" >&2; exit 1; }; }
need sbin/screen            "QNX SDP 8.0 Screen Base Graphics"
need lib/dll/screen-sw.so   "QNX SDP 8.0 Screen Base Graphics"
need bin/vncserv            "QNX SDP 8.0 VNC server for QNX Screen"
need usr/sbin/mtouch        "QNX SDP 8.0 Screen Device Input Utilities"
for f in libmtouch-virtio.so tactile-probe tactile-guard tactile-verify fingerpaint; do
    [ -f "$repo/build/$arch/$f" ] || { echo "make-image.sh: build/$arch/$f missing; run make first" >&2; exit 1; }
done

key=
for k in "$HOME/.ssh/id_ed25519.pub" "$HOME/.ssh/id_rsa.pub"; do
    [ -f "$k" ] && { key=$k; break; }
done
[ -n "$key" ] || { echo "make-image.sh: no ssh public key in ~/.ssh (make one with ssh-keygen)" >&2; exit 1; }

mkdir -p "$dir/local/snippets" "$dir/local/tactile"
# the config as installed in the image: scaling file next to it
sed 's|/etc/system/config/scaling-tactile.conf|/system/tactile/etc/scaling-tactile.conf|' \
    "$repo/target/mtouch-tactile.conf" > "$dir/local/tactile/mtouch-tactile.conf"

b=$repo/build/$arch
cat > "$dir/local/snippets/system_files.custom" <<EOF
# Written by tactile-qnx host/make-image.sh. Paths on the left are inside the
# system partition (mounted at /system); on the right, files from the SDP or
# from the Tactile build.

# Screen with its software renderer, the VNC server, the touch service
/bin/screen=sbin/screen
/bin/vncserv=bin/vncserv
/bin/mtouch=usr/sbin/mtouch
/lib/libscreen.so.1=usr/lib/libscreen.so.1
/lib/libWFD.so.1=usr/lib/libWFD.so.1
/lib/libscrmem.so.1=lib/libscrmem.so.1
/lib/libmemobj.so.1=lib/libmemobj.so.1
/lib/libswblit.so=usr/lib/libswblit.so.1
/lib/libyuv.so=usr/lib/libyuv.so
/lib/libpng16.so.16=usr/lib/libpng16.so.16
/lib/libinputevents.so.1=lib/libinputevents.so.1
/lib/libmtouch-calib.so.1=lib/libmtouch-calib.so.1
/lib/libhiddi.so.1=lib/libhiddi.so.1
/lib/libkalman.so.1=lib/libkalman.so.1
/lib/dll/screen-sw.so=lib/dll/screen-sw.so
/lib/dll/screen-stdbuf.so=lib/dll/screen-stdbuf.so
/tactile/etc/graphics.conf=$QNX_TARGET/usr/share/screen/graphics-virtual-display.conf

# Tactile
/lib/libmtouch-virtio.so=$b/libmtouch-virtio.so
[perms=0755] /tactile/bin/tactile-probe=$b/tactile-probe
[perms=0755] /tactile/bin/tactile-guard=$b/tactile-guard
[perms=0755] /tactile/bin/tactile-verify=$b/tactile-verify
[perms=0755] /tactile/bin/fingerpaint=$b/fingerpaint
[perms=0755] /tactile/bin/start-tactile.sh=$repo/target/start-tactile.sh
[perms=0755] /tactile/bin/load.sh=$repo/target/load.sh
/tactile/etc/mtouch-tactile.conf=$dir/local/tactile/mtouch-tactile.conf
/tactile/etc/scaling-tactile.conf=$repo/target/scaling-tactile.conf
EOF

cat > "$dir/local/snippets/post_start.custom" <<'EOF'
# Written by tactile-qnx host/make-image.sh: Screen on the virtual display,
# the VNC server on port 5900, then mtouch with the Tactile driver.
screen -c /system/tactile/etc/graphics.conf
vncserv
PREFIX=/system/tactile sh /system/tactile/bin/start-tactile.sh > /dev/null 2>&1
EOF

cat > "$dir/local/snippets/profile.custom" <<'EOF'
# Written by tactile-qnx host/make-image.sh
export PATH=$PATH:/system/tactile/bin
EOF

cd "$dir"
mkqnximage --noprompt --type=qemu --arch=$arch --graphics=no --ssh-ident="$key" --build
echo "make-image.sh: image in $dir/output; boot it with host/run-qemu.sh $dir/output"
