#!/bin/sh
# Usage: dis.sh <symbol>...  — print a function from the pre-generated ARMv7 disassembly
# (exits 1, naming it, when a symbol isn't there)
D="$(dirname "$0")/../re/disasm.txt"
status=0
for s in "$@"; do
  awk -v h="<$s>:" 'index($0, h) && /^[0-9a-f]+ </ {p=1; print; next} p && /^[0-9a-f]+ </ {exit} p {print} END {exit !p}' "$D" ||
    { echo "dis.sh: no $s" >&2; status=1; }
done
exit $status
