#!/bin/sh
# Install Tactile on a running QNX 8.0 target from a copied build directory.
#
#   host$ scp -P 2222 -r build/x86_64 target/* root@localhost:/data/tmp-tactile/
#   qnx#  sh /data/tmp-tactile/install.sh /data/tmp-tactile
#
# Images made by mkqnximage keep /system read-only and /data read-write, so
# everything goes under one prefix (default /data/tactile). Set PREFIX to use
# another writable place.
set -e
src=${1:-.}
PREFIX=${PREFIX:-/data/tactile}
[ -d "$src/x86_64" ] && bin="$src/x86_64" || bin="$src"

mkdir -p "$PREFIX/lib" "$PREFIX/bin" "$PREFIX/etc"
cp "$bin/libmtouch-virtio.so" "$PREFIX/lib/"
for t in tactile-probe tactile-guard tactile-verify fingerpaint; do
    cp "$bin/$t" "$PREFIX/bin/" && chmod 755 "$PREFIX/bin/$t"
done
cp "$src/start-tactile.sh" "$src/load.sh" "$PREFIX/bin/"
chmod 755 "$PREFIX/bin/start-tactile.sh" "$PREFIX/bin/load.sh"
cp "$src/scaling-tactile.conf" "$PREFIX/etc/"
sed "s|/etc/system/config/scaling-tactile.conf|$PREFIX/etc/scaling-tactile.conf|" \
    "$src/mtouch-tactile.conf" > "$PREFIX/etc/mtouch-tactile.conf"

echo "tactile: installed in $PREFIX"
echo "  export PATH=$PREFIX/bin:\$PATH"
echo "  tactile-probe -n 5        check the device"
echo "  start-tactile.sh          start mtouch with Tactile"
