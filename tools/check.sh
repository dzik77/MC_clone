#!/usr/bin/env bash
# The gate every step has to pass: build, unit tests, and the smoke test on both GPUs.
# A failed build stops it at once, so old binaries are never tested by mistake.
#
#   tools/check.sh           about 20 seconds
#   tools/check.sh --asan    also the sanitizer build with its own smoke test, about a minute
#   tools/check.sh --compare <folder>   also compare the pictures with an earlier run
set -uo pipefail
cd "$(dirname "$0")/.."

with_asan=false compare=""
while [ $# -gt 0 ]; do
    case "$1" in
        --asan) with_asan=true ;;
        --compare) compare="$2"; shift ;;
    esac
    shift
done
logs=test-output/logs
mkdir -p "$logs"
failures=0
report() { # name, exit code, log
    if [ "$2" -eq 0 ]; then echo "ok      $1"; else echo "FAILED  $1"; failures=$((failures + 1)); tail -40 "$3"; fi
}

build() { # folder, extra cmake options
    local folder=$1; shift
    { [ -f "$folder/build.ninja" ] || cmake -S . -B "$folder" -G Ninja "$@"; } && cmake --build "$folder"
}

build build-release -DCMAKE_BUILD_TYPE=Release > "$logs/build.log" 2>&1
code=$?
grep -E "error|FAILED" "$logs/build.log" | head -20
# Warnings of the libraries are not ours to fix.
grep "warning:" "$logs/build.log" | grep -v -E "_deps|deps/|fastsimd" | sort -u | head -20
report build $code "$logs/build.log"
[ $code -eq 0 ] || exit 1

# These do not depend on each other. The sanitizer build runs with low priority next to them.
ctest --test-dir build-release -j 8 --output-on-failure > "$logs/ctest.log" 2>&1 & unit=$!
tools/play_test.py smoke --out test-output/smoke-nvidia > "$logs/nvidia.log" 2>&1 & nvidia=$!
tools/play_test.py smoke --gpu integrated --bots 4 --out test-output/smoke-integrated > "$logs/integrated.log" 2>&1 & integrated=$!
tools/play_test.py movement --out test-output/movement > "$logs/movement.log" 2>&1 & movement=$!
tools/play_test.py players --bots 6 --out test-output/players > "$logs/players.log" 2>&1 & players=$!
tools/play_test.py menus --out test-output/menus > "$logs/menus.log" 2>&1 & menus=$!
tools/play_test.py survival --server-args "--mode survival" --out test-output/survival > "$logs/survival.log" 2>&1 & survival=$!
tools/play_test.py animals --server-args "--mode survival --creatures 1" --out test-output/animals > "$logs/animals.log" 2>&1 & animals=$!
tools/play_test.py monsters --server-args "--mode survival --creatures 1 --time 54000" --out test-output/monsters > "$logs/monsters.log" 2>&1 & monsters=$!
tools/play_test.py light --out test-output/light > "$logs/light.log" 2>&1 & light=$!
tools/play_test.py swim --server-args "--spawn-x -64 --spawn-z -64" --out test-output/swim > "$logs/swim.log" 2>&1 & swim=$!
tools/play_test.py look --server-args "--spawn-x 320 --spawn-z 592 --weather 100 --time 35300" --out test-output/weather > "$logs/weather.log" 2>&1 & weather=$!
tools/play_test.py travel --out test-output/travel > "$logs/travel.log" 2>&1 & travel=$!
if $with_asan; then
    (nice bash -c "$(declare -f build); build build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZE=address,undefined" \
        && ctest --test-dir build-asan -j 8 --output-on-failure \
        && tools/play_test.py smoke --build build-asan --gpu integrated --bots 2 --out test-output/asan \
        && ! grep -hE "ERROR: AddressSanitizer|runtime error" test-output/asan/*.log) > "$logs/asan.log" 2>&1 & asan=$!
fi
wait $unit; report "unit tests" $? "$logs/ctest.log"
wait $nvidia; report "smoke on NVIDIA" $? "$logs/nvidia.log"
wait $integrated; report "smoke on the integrated GPU with 4 bots" $? "$logs/integrated.log"
wait $movement; report "movement at different frame rates" $? "$logs/movement.log"
wait $players; report "other players" $? "$logs/players.log"
wait $menus; report "menus" $? "$logs/menus.log"
wait $survival; report "survival" $? "$logs/survival.log"
wait $animals; report "animals" $? "$logs/animals.log"
wait $monsters; report "monsters" $? "$logs/monsters.log"
wait $light; report "light in a cave" $? "$logs/light.log"
wait $swim; report "swimming" $? "$logs/swim.log"
wait $weather; report "snow at sunset" $? "$logs/weather.log"
wait $travel; report "a long flight" $? "$logs/travel.log"
if $with_asan; then wait $asan; report "sanitizers" $? "$logs/asan.log"; fi
[ -z "$compare" ] || tools/compare_images.py "$compare" test-output/smoke-nvidia
exit $failures
