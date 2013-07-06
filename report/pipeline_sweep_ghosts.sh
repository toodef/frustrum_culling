#!/usr/bin/env bash
# Full pipeline WITH the ghost pass (culled cubes drawn at alpha 0.2), 100k..20M.
#   bash report/pipeline_sweep_ghosts.sh > report/pipeline_ghosts.log
set -u
BIN=./build/frustrum_culling_cpp.exe

for n in 100000 300000 1000000 3000000 5000000 10000000 20000000; do
    for m in cpu gpu mask; do
        "$BIN" --count "$n" --mode "$m" --frames 40 2>&1 | grep BENCH
    done
done

echo "PIPELINE GHOSTS SWEEP DONE"
