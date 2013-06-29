#!/usr/bin/env bash
# Cull-only sweep, 5M .. 500M cubes, procedural data (hash from the index), so
# nothing is stored per cube. GS runs with a one-vertex feed (one GS invocation
# per cube); the triangle feed is measured separately as a comparison.
set -u
cd /c/workspace/projects/frustrum_culling || exit 1
OUT=report/cull_proc.csv
: > "$OUT"
echo "mode,cubes,feed,frames,test_ms,submit_ms,gpu_ms,readback_ms,total_ms,visible" >> "$OUT"

run() { # $1=mode $2=count $3=frames $4=extra flags
  line=$(./build/frustrum_culling_cpp.exe --count "$2" --mode "$1" --cull-only --proc $4 --frames "$3" 2>/dev/null | grep '^CULLBENCH')
  if [ -z "$line" ]; then echo "$1,$2,FAILED" >> "$OUT"; return; fi
  echo "$line"
  cubes=$2
  frames=$(echo "$line" | sed -E 's/.*frames=([0-9]+).*/\1/')
  vis=$(echo "$line" | sed -E 's/.*visible=([0-9]+).*/\1/')
  feed=$(echo "$line" | sed -E 's/.*feed=([^ ]+).*/\1/')
  if [ "$1" = "cpu" ]; then
    test=$(echo "$line" | sed -E 's/.*test_ms=([0-9.]+).*/\1/')
    echo "CPU,$cubes,$feed,$frames,$test,0,0,0,$test,$vis" >> "$OUT"
  else
    sub=$(echo "$line" | sed -E 's/.*submit_ms=([0-9.]+).*/\1/')
    gpu=$(echo "$line" | sed -E 's/.*gpu_ms=([0-9.]+).*/\1/')
    rb=$(echo "$line" | sed -E 's/.*readback_ms=([0-9.]+).*/\1/')
    tot=$(echo "$line" | sed -E 's/.*total_ms=([0-9.]+).*/\1/')
    echo "GS,$cubes,$feed,$frames,0,$sub,$gpu,$rb,$tot,$vis" >> "$OUT"
  fi
}

# main curve: 5M .. 500M
for m in cpu gs; do
  run "$m"    5000000 8 ""
  run "$m"   10000000 8 ""
  run "$m"   20000000 6 ""
done
for m in cpu gs; do
  run "$m"   50000000 4 ""
  run "$m"  100000000 3 ""
  run "$m"  200000000 3 ""
done
for m in cpu gs; do
  run "$m"  300000000 2 ""
  run "$m"  500000000 2 ""
done

# triangle feed comparison (36 vertices per cube) at three sizes
for m in cpu gs; do
  run "$m"    5000000 6 "--gs-tri"
  run "$m"   20000000 4 "--gs-tri"
  run "$m"   50000000 3 "--gs-tri"
done
echo "PROC SWEEP DONE"
