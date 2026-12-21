#!/usr/bin/env bash
# Disassembles the functions whose demangled name matches a regex, from one variant's build,
# to check what the compiler generated for a hot loop.
#
# usage: scripts/dump_asm.sh <variant> <experiment> <regex>
# example: scripts/dump_asm.sh release-O3-fastmath 07_simd 'autovec::sum'
set -euo pipefail

if (($# != 3)); then
    sed -n 5,6p "$0" >&2
    exit 2
fi
variant=$1 experiment=$2 regex=$3
root=$(cd "$(dirname "$0")/.." && pwd)
bin="$root/build/$variant/experiments/cachelab_$experiment"
[[ -x $bin ]] || { echo "not built: $bin (run: cmake --preset $variant && cmake --build --preset $variant)" >&2; exit 1; }

# llvm-objdump on macOS, GNU objdump on Linux; both print "<addr> <name>:" before each function.
objdump -d -C --no-show-raw-insn "$bin" |
    awk -v re="$regex" '
        /^[0-9a-f]+ <.*>:$/ { show = ($0 ~ re); if (show) { found = 1; print "" } }
        /^$/ { show = 0 }
        show { print }
        END { if (!found) { print "no function matches: " re > "/dev/stderr"; exit 1 } }'
