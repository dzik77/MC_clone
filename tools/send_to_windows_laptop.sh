#!/usr/bin/env bash
# Builds the Windows version and sends it to the laptop. The work is done by send_to_windows.sh, only the target differs.
#
#   tools/send_to_windows_laptop.sh             build and send
#   tools/send_to_windows_laptop.sh --no-send   only build the package
#
# Tell it once where to send. This stays on your computer, in .git/config:
#   git config game.windowsLaptop <name of the laptop in Tailscale>
#   git config game.windowsLaptopUser <your user name on the laptop>    (only needed if the laptop accepts SSH)
# Without SSH the zip arrives in the Downloads folder of the laptop.
set -euo pipefail
cd "$(dirname "$0")/.."

WINDOWS_PC=$(git config game.windowsLaptop) || {
    echo "FAILED: no laptop to send to, see the top of this script" >&2
    exit 1
}
WINDOWS_USER=$(git config game.windowsLaptopUser || true)
export WINDOWS_PC WINDOWS_USER
exec tools/send_to_windows.sh "$@"
