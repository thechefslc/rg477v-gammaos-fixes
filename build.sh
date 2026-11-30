#!/bin/bash
# Build the helpers (static arm64) and assemble the Magisk module in build/rg477v_fixes.
set -e; cd "$(dirname "$0")"
mkdir -p build
for p in vibebridge rumbletest chargeled; do aarch64-linux-gnu-gcc -static -O2 -Wall -o build/$p src/$p.c; done
rm -rf build/rg477v_fixes build/rg477v_fixes.zip; cp -r module build/rg477v_fixes; cp build/vibebridge build/rumbletest build/chargeled build/rg477v_fixes/
(cd build/rg477v_fixes && zip -qr ../rg477v_fixes.zip .)
echo "built build/rg477v_fixes.zip (installable from the Magisk app)"
