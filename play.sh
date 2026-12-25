#!/usr/bin/env bash
# Builds the game if needed and starts it on the NVIDIA card. Worlds are kept in worlds/, settings in
# settings.txt. "Singleplayer" in the title screen starts a server by itself.
# Usage: ./play.sh [extra client options]
set -euo pipefail
cd "$(dirname "$0")"

cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build build-release
cd build-release

# Without these two variables Linux picks the graphics built into the processor.
# They do nothing on a computer without an NVIDIA card.
if command -v nvidia-smi > /dev/null; then
    export __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia
fi
exec ./client_app --data .. "$@"
