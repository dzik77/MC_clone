#!/usr/bin/env bash
# Builds the game if needed, then starts a server and the client on the NVIDIA card.
# Usage: ./play.sh [extra client options]
set -euo pipefail
cd "$(dirname "$0")"

cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build build-release
cd build-release

# An older server may still be running. The client must not end up on that one, so take a free port.
port=1234
while ss -Huln "sport = :$port" 2> /dev/null | grep -q .; do port=$((port + 1)); done
[ "$port" = 1234 ] || echo "Port 1234 is taken by another program, using $port instead."

./server_app --port "$port" --world ../worlds/default < /dev/null &
server_pid=$!
trap 'kill "$server_pid" 2> /dev/null || true' EXIT

# Without these two variables Linux picks the graphics built into the processor.
# They do nothing on a computer without an NVIDIA card.
if command -v nvidia-smi > /dev/null; then
    export __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia
fi
./client_app --port "$port" "$@"
