#!/bin/sh
# Assemble the landing page in build/site from site/index.html and the images and film in docs/.
#   site/build.sh && npx wrangler deploy        (wrangler.jsonc points at build/site)
set -eu
cd "$(dirname "$0")/.."
out=build/site
rm -rf "$out"
mkdir -p "$out/img/gif" "$out/img/screens" "$out/img/clips" "$out/img/hands" "$out/video"
cp site/index.html "$out/"
cp docs/img/logo-on-dark.svg docs/img/logo-mark.svg docs/img/banner.png docs/img/architecture-excalidraw.png "$out/img/"
cp docs/img/gif/composition.gif \
   docs/img/gif/crash-recovery.gif docs/img/gif/mcp-agent.gif "$out/img/gif/"
cp docs/img/clips/*.mp4 docs/img/clips/*.webm docs/img/clips/*.jpg "$out/img/clips/"
cp docs/img/hands/hand.js "$out/img/hands/"
cp docs/img/screens/06-latency.png docs/img/screens/09-e2e.png "$out/img/screens/"
cp docs/video/tactile-demo.mp4 docs/video/poster.jpg "$out/video/"
mkdir -p "$out/docs/evidence"
cp -r docs/img "$out/docs/"
(cd docs && find evidence -name "*.png" -exec cp --parents {} "../$out/docs/" \;)
echo "site: $(du -sh "$out" | cut -f1) in $out"
