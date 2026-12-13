#!/bin/bash
# Builds the Android release's reverse-engineering groundwork in re/android/ (never committed) from
# your own unpacked APK (unzip it first):
#   tools/re_setup_android.sh <unpacked APK folder>
# Needs llvm-nm / llvm-objdump and Ghidra (GHIDRA=/opt/ghidra by default). Produces, per native
# library of the game (lib/<abi>/lib*_native.so, Thumb-2, its functions exported by name):
#   re/android/<lib>/symbols.txt, disasm.txt     llvm-nm -D, llvm-objdump
#   re/android/<lib>/decomp.c, functions.tsv, features.jsonl, ghidra/
# and for the Java side (classes.dex): re/android/dex/decomp.c, functions.tsv (Ghidra's Dalvik).
set -e
[ $# -eq 1 ] || { sed -n 2,4p "$0"; exit 1; }
R="$(cd "$(dirname "$0")/.." && pwd)"; T="$R/tools"; G="${GHIDRA:-/opt/ghidra}/support/analyzeHeadless"
A="$1"
# (Ghidra exits 0 when a script fails: each exporter's closing line in the log says it wrote its file)
finished() { log="$1"; shift; for x in "$@"; do grep -q "$x: " "$log" || { echo "$x didn't finish: see $log" >&2; exit 1; }; done; }
for so in "$A"/lib/*/lib*_native.so; do
    n="$(basename "$so" .so)"; o="$R/re/android/$n"
    mkdir -p "$o/ghidra"
    echo "native: $n"
    llvm-nm -D -n --defined-only "$so" > "$o/symbols.txt"
    llvm-objdump -d --triple=thumbv7 "$so" > "$o/disasm.txt"
    rm -f "$o/decomp.c" "$o/functions.tsv" "$o/features.jsonl" # (no earlier run's left to pass for this one's)
    "$G" "$o/ghidra" "$n" -import "$so" -overwrite -scriptPath "$T/ghidra" \
        -postScript ExportDecomp.java "$o" -postScript ExportFeatures.java "$o/features.jsonl" > "$o/ghidra.log" 2>&1
    finished "$o/ghidra.log" ExportDecomp ExportFeatures
done
if [ -f "$A/classes.dex" ]; then
    o="$R/re/android/dex"; mkdir -p "$o/ghidra"
    echo "dex"
    rm -f "$o/decomp.c" "$o/functions.tsv"
    "$G" "$o/ghidra" dex -import "$A/classes.dex" -overwrite -scriptPath "$T/ghidra" \
        -postScript ExportDecomp.java "$o" > "$o/ghidra.log" 2>&1
    finished "$o/ghidra.log" ExportDecomp
fi
echo "done: re/android"
