#!/usr/bin/env bash
# Mask-only sweep: CPU mask vs GPU mask round trip.
#   ./mask_sweep.sh > mask_sweep.log
set -u
BIN=./build/frustrum_culling_cpp.exe

echo "# procedural cloud, nothing stored per cube"
for n in 1000000 5000000 10000000 20000000 50000000 100000000 200000000 500000000; do
    for m in cpu mask; do
        "$BIN" --count "$n" --mode "$m" --cull-only --proc --frames 3 2>&1 | grep MASKBENCH
    done
done

echo "# stored array, 48 bytes per cube (upload included)"
for n in 1000000 3000000 5000000; do
    for m in cpu mask; do
        "$BIN" --count "$n" --mode "$m" --cull-only --frames 3 2>&1 | grep MASKBENCH
    done
done

echo "MASK SWEEP DONE"
