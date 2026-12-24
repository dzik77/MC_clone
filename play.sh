#!/usr/bin/env bash
# Builds the game if needed, then starts a server and the client on the NVIDIA card.
# Usage: ./play.sh [extra client options]
set -euo pipefail
cd "$(dirname "$0")"

cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build build-release
cd build-release

./server_app < /dev/null &
server_pid=$!
trap 'kill "$server_pid" 2> /dev/null || true' EXIT

# Without these two variables Linux picks the graphics built into the processor.
# They do nothing on a computer without an NVIDIA card.
if command -v nvidia-smi > /dev/null; then
    export __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia
fi
./client_app "$@"
