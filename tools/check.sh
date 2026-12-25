#!/usr/bin/env bash
# The gate every step has to pass: build, unit tests, and the smoke test on both GPUs.
# A failed build stops it at once, so old binaries are never tested by mistake.
#
#   tools/check.sh           about a minute
#   tools/check.sh --asan    also the sanitizer build with its own smoke test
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

# Runs one check in the background and remembers it. finish waits for all of them and reports.
names=() pids=() files=()
start() { # name, log, command...
    local name=$1 log=$logs/$2.log; shift 2
    "$@" > "$log" 2>&1 &
    names+=("$name") pids+=($!) files+=("$log")
}
play() { # name, scenario, folder, further options
    local name=$1 scenario=$2 folder=$3; shift 3
    start "$name" "$folder" tools/play_test.py "$scenario" --out "test-output/$folder" "$@"
}
finish() {
    for i in "${!pids[@]}"; do wait "${pids[$i]}"; report "${names[$i]}" $? "${files[$i]}"; done
    names=() pids=() files=()
}
sanitizers() {
    build build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZE=address,undefined \
        && ctest --test-dir build-asan -j 8 --output-on-failure \
        && tools/play_test.py smoke --build build-asan --gpu integrated --bots 2 --out test-output/asan \
        && ! grep -hE "ERROR: AddressSanitizer|runtime error" test-output/asan/*.log
}

# First those that measure how smoothly something moves. With twenty games running at once they would
# only measure how busy the computer is.
play "movement at different frame rates" movement movement
play "other players" players players --bots 6
play "a long flight" travel travel
play "joining over a bad line" look bad-line --line 20000,8 # its router can hold only 20 KB
finish
play "a flight faster than the world is made" travel travel-fast --client-args "--speed 200"
finish

# The others do not depend on each other or on time.
FLAT="--spawn-x 345 --spawn-z 64" # savanna. At the usual start there are cliffs, and the scripted player only walks straight ahead.
start "unit tests" ctest ctest --test-dir build-release -j 8 --output-on-failure
play "smoke on NVIDIA" smoke smoke-nvidia
play "smoke on the integrated GPU with 4 bots" smoke smoke-integrated --gpu integrated --bots 4
play "menus" menus menus
play "survival" survival survival --server-args "--mode survival"
play "animals" animals animals --server-args "--mode survival --creatures 1 --only-creature 2 $FLAT"
play "monsters" monsters monsters --server-args "--mode survival --creatures 1 --time 54000"
play "a clucker" creature clucker --server-args "--mode survival --creatures 1 --only-creature 7 $FLAT" --client-args "--creature 7"
play "a bristler" creature bristler --server-args "--mode survival --creatures 1 --only-creature 8 --spawn-x 352 --spawn-z 144" --client-args "--creature 8"
play "a skitter" creature skitter --server-args "--mode survival --creatures 1 --only-creature 9 --time 54000 $FLAT" --client-args "--creature 9"
play "fish" creature fish --server-args "--creatures 1 --only-creature 10 --spawn-x -64 --spawn-z -64" --client-args "--creature 10"
play "a settler in a village" creature settler --server-args "--creatures 1 --only-creature 11 --spawn-x 345 --spawn-z 64" --client-args "--creature 11"
play "a bucket of water" water water --server-args "--mode survival"
play "chat" chat chat --bots 2
play "a night in bed" bed bed --server-args "--time -1 --mode survival --creatures 0 --spawn-x 365 --spawn-z 80"
play "a door" door door --server-args "--mode survival --spawn-x 365 --spawn-z 80"
play "a tree from a sapling" sapling sapling --server-args "--mode survival --growth 40 --spawn-x 365 --spawn-z 80"
play "sowing and reaping" farm farm --server-args "--mode survival --growth 300 --spawn-x 365 --spawn-z 80"
play "the map" map map --bots 3 --server-args "$FLAT"
play "light in a cave" light light
play "particles" particles particles
finish # in two groups: with more than thirty games at once, players no longer get far enough in the time they have
play "swimming" swim swim --server-args "--spawn-x -64 --spawn-z -64"
play "snow at sunset" look weather --server-args "--spawn-x 320 --spawn-z 592 --weather 100 --time 35300"
play "through a door in the forest" quiet quiet-door --server-args "--spawn-x 320 --spawn-z 150 --strangers 0"
play "the offices" quiet quiet-offices --server-args "--dimension 1 --spawn-x -30 --spawn-z -70 --strangers 0"
play "the pools" quiet quiet-pools --server-args "--dimension 2 --spawn-x 8 --spawn-z 8 --strangers 0"
play "the street" quiet quiet-street --server-args "--dimension 3 --spawn-x 8 --spawn-z 8 --strangers 0"
play "strangers" strangers strangers --server-args "--dimension 1 --spawn-x -30 --spawn-z -70 --stranger-rate 70"
play "the night of the animals" oddnight oddnight --server-args "--creatures 1 --only-creature 2 --time 342500"
if $with_asan; then start "sanitizers" asan nice bash -c "$(declare -f build sanitizers); sanitizers"; fi
finish
[ -z "$compare" ] || tools/compare_images.py "$compare" test-output/smoke-nvidia
exit $failures
