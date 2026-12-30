#!/bin/sh
# Regenerates spice/ref/* from the netlists. Development only: the tests read the committed reference files.
# Needs ngspice (brew install ngspice).
set -e
cd "$(dirname "$0")"
mkdir -p ref
for net in *.cir; do
    echo "== $net"
    ngspice -b "$net" 2>&1 | grep -i -E 'error|warning|fail|^(vmax|vmin|t1|t2|v\(e1[3-6]\)|peak) ' || true
done
ls -l ref
