#!/usr/bin/env bash
# Builds each variant and runs every experiment into
# results/<machine-id>/<yyyy-mm-dd>/<variant>/<experiment>.jsonl.
#
# usage: scripts/run_all.sh [--variants "release-O3 release-O3-novec"] [--sudo] [--quick] [-- runner args]
#   --sudo   run the benchmarks (not the build) through sudo, for kperf counters on macOS
#   --quick  smoke run: two sweep points per case, few reps
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
variants="release-O3 release-O3-native release-O3-novec release-O3-fastmath"
use_sudo=0
extra=()
while (($#)); do
    case $1 in
        --variants) variants=$2; shift 2 ;;
        --sudo) use_sudo=1; shift ;;
        --quick) extra+=(--quick); shift ;;
        --) shift; extra+=("$@"); break ;;
        -h|--help) sed -n 2,7p "$0"; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

runner=()
if ((use_sudo)); then
    sudo -v
    runner=(sudo)
fi

date=$(date -u +%Y-%m-%d)
for variant in $variants; do
    echo "== $variant: build"
    cmake --preset "$variant" -DCACHELAB_BUILD_TESTS=OFF >/dev/null
    cmake --build --preset "$variant" >/dev/null

    bin="$root/build/$variant/experiments"
    machine=$("$bin/cachelab_00_noop" --quick --counters none --filter '^00_noop/empty-loop$' --out /dev/stdout 2>/dev/null |
        sed -n 's/.*"machine_id":"\([^"]*\)".*/\1/p' | head -1)
    [[ -n $machine ]] || { echo "cannot determine the machine id" >&2; exit 1; }
    out="$root/results/$machine/$date/$variant"
    mkdir -p "$out"

    # The source tree, not the build directory, defines the experiments: stale binaries are skipped.
    for dir in "$root"/experiments/[0-9]*/; do
        exp=$(basename "$dir")
        exe="$bin/cachelab_$exp"
        echo "== $variant: $exp"
        ${runner[@]+"${runner[@]}"} "$exe" --out "$out/$exp.jsonl" ${extra[@]+"${extra[@]}"}
    done
    if ((use_sudo)); then sudo chown -R "$(id -u):$(id -g)" "$root/results/$machine"; fi
done
echo "results in results/$machine/$date"
