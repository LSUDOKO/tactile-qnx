#!/bin/sh
# Install Tactile on a running QNX 8.0 target from a copied build directory:
#
#   host$ scp -r build/x86_64 target/* root@<guest>:/tmp/tactile/
#   qnx#  sh /tmp/tactile/install.sh /tmp/tactile
set -e
src=${1:-.}
[ -d "$src/x86_64" ] && bin="$src/x86_64" || bin="$src"

cp "$bin/libmtouch-virtio.so" /usr/lib/
for t in tactile-probe tactile-guard tactile-verify fingerpaint; do
    cp "$bin/$t" /usr/bin/ && chmod 755 /usr/bin/$t
done
mkdir -p /etc/system/config
cp "$src/mtouch-tactile.conf" "$src/scaling-tactile.conf" /etc/system/config/
cp "$src/start-tactile.sh" "$src/load.sh" /usr/bin/
chmod 755 /usr/bin/start-tactile.sh /usr/bin/load.sh
echo "tactile: installed. Check the device with 'tactile-probe -n 5', then run start-tactile.sh"
