#!/usr/bin/env bash
# Builds the Windows version of the code as it is now, and sends it to a Windows PC over Tailscale.
#
#   tools/send_to_windows.sh             build and send
#   tools/send_to_windows.sh --no-send   only build the package
#
# If the PC accepts SSH, the folder "IntroductionGame" on its desktop is updated directly. If not, Tailscale's own
# file transfer is used. That can only write to the Downloads folder, so the zip has to be unpacked by hand.
#
# Tell it once where to send. This stays on your computer, in .git/config:
#   git config game.windowsPc <name of the PC in Tailscale>
#   git config game.windowsUser <your user name on that PC>
# tools/send_to_windows_laptop.sh does the same for a second computer.
# WINDOWS_PC, WINDOWS_USER and WINDOWS_FOLDER=C:/some/folder choose something else for one run.
# Needs the Ubuntu packages g++-mingw-w64-x86-64-posix, ninja-build and zip.
set -euo pipefail
cd "$(dirname "$0")/.."

pc=${WINDOWS_PC:-$(git config game.windowsPc || true)}
# Without a user name SSH is not tried. An empty WINDOWS_USER= means "no user name", so there is no ":" here.
user=${WINDOWS_USER-$(git config game.windowsUser || true)}
folder=${WINDOWS_FOLDER:-C:/Users/${user:-<you>}/Desktop}

name=IntroductionGame
build=build-windows
package=build-binaries/live
fail() { echo "FAILED: $*" >&2; exit 1; }

for tool in x86_64-w64-mingw32-g++-posix cmake ninja zip tailscale; do
    command -v "$tool" > /dev/null || fail "$tool is not installed"
done

echo "Building..."
mkdir -p "$build"
log=$build/build.log
{
    cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=tools/windows-toolchain.cmake -DCMAKE_EXE_LINKER_FLAGS=-static \
        && cmake --build "$build" --target client_app server_app
} > "$log" 2>&1 || { grep -E "error|FAILED" "$log" | head -20; fail "the build, see $log"; }

echo "Packing..."
rm -rf "./$package/$name"
mkdir -p "$package/$name"
cp -r "$build"/{client_app.exe,server_app.exe,Shaders,textures} "$package/$name/"
version="$(git rev-parse --abbrev-ref HEAD) $(git rev-parse --short HEAD)"
git diff --quiet --ignore-submodules HEAD || version+=" with uncommitted changes"
echo "$version, built $(date '+%Y-%m-%d %H:%M')" > "$package/$name/version.txt"
# Windows wants \r\n at the end of each line of a .bat file.
sed 's/$/\r/' > "$package/$name/start-game.bat" <<'BAT'
@echo off
rem Starts the server in a small window of its own, and then the game. Close the server window when you are done.
cd /d "%~dp0"
start "Game server" /min server_app.exe
timeout /t 2 /nobreak > nul
client_app.exe
if errorlevel 1 pause
BAT
rm -f "$package/$name.zip"
(cd "$package" && zip -qr "$name.zip" "$name")
echo "Built: $(cat "$package/$name/version.txt")"
[ "${1:-}" != "--no-send" ] || { echo "Package: $package/$name.zip"; exit 0; }

[ -n "$pc" ] || fail "no PC to send to, see the top of this script"
address=$(tailscale ip -4 "$pc") || fail "Tailscale does not know a computer called $pc"
ssh=(ssh -o BatchMode=yes -o ConnectTimeout=4 -o StrictHostKeyChecking=accept-new "$user@$address")
if [ -n "$user" ] && "${ssh[@]}" exit 2> /dev/null; then
    echo "Sending to $folder/$name on $pc..."
    tar -C "$package" -cf - "$name" | "${ssh[@]}" "tar -xf - -C \"$folder\"" \
        || fail "could not write to $folder. Close the game and its server window on $pc, and try again"
    echo "Done. Start $folder/$name/start-game.bat"
else
    echo "No SSH to $pc, so the zip goes to its Downloads folder..."
    tailscale file cp --update-interval 0 "$package/$name.zip" "$pc:" || fail "Tailscale could not send the file"
    echo "Done. On $pc: unpack Downloads/$name.zip to $folder, then start start-game.bat"
fi
