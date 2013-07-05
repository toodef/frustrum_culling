#!/usr/bin/env bash
# Full pipeline (with drawing), three culling paths, 100k .. 20M cubes.
#   bash report/pipeline_sweep.sh > report/pipeline_sweep.log
set -u
BIN=./build/frustrum_culling_cpp.exe

for n in 100000 300000 1000000 3000000 5000000 10000000 20000000; do
    for m in cpu gpu mask; do
        "$BIN" --count "$n" --mode "$m" --frames 40 --no-ghosts 2>&1 | grep BENCH
    done
done

echo "PIPELINE SWEEP DONE"
