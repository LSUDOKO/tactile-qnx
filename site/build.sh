#!/bin/sh
# Assemble the landing page in build/site from site/index.html and the images and film in docs/.
#   site/build.sh && npx wrangler deploy        (wrangler.jsonc points at build/site)
set -eu
cd "$(dirname "$0")/.."
out=build/site
rm -rf "$out"
mkdir -p "$out/img/gif" "$out/img/screens" "$out/video"
cp site/index.html "$out/"
cp docs/img/logo-on-dark.svg docs/img/logo-mark.svg docs/img/banner.png docs/img/architecture-excalidraw.png "$out/img/"
cp docs/img/gif/ten-fingers.gif docs/img/gif/rotate.gif docs/img/gif/swipe-4.gif docs/img/gif/composition.gif \
   docs/img/gif/crash-recovery.gif docs/img/gif/mcp-agent.gif "$out/img/gif/"
cp docs/img/screens/06-latency.png docs/img/screens/09-e2e.png "$out/img/screens/"
cp docs/video/tactile-demo.mp4 docs/video/poster.jpg "$out/video/"
echo "site: $(du -sh "$out" | cut -f1) in $out"
