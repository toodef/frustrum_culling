#!/usr/bin/env bash
# Sweep cube counts x culling paths, no ghosts, and collect one BENCH line each.
set -u
cd /c/workspace/projects/frustrum_culling || exit 1
OUT=report/bench.csv
mkdir -p report
: > "$OUT"
echo "mode,cubes,bench_frames,avg_fps,avg_ms,cpu_cull_ms,gpu_cull_ms,upload_ms,readback_ms,visible" >> "$OUT"

run() { # $1=mode $2=count $3=frames
  line=$(./build/frustrum_culling_cpp.exe --count "$2" --mode "$1" --frames "$3" --no-ghosts 2>/dev/null | grep '^BENCH')
  if [ -z "$line" ]; then echo "$1,$2,FAILED" >> "$OUT"; return; fi
  echo "$line" | sed -E 's/^BENCH culling=([^ ]+) +cubes=([0-9]+) frames=([0-9]+) avg_fps=([0-9.]+) avg_ms=([0-9.]+) cpu_cull=([0-9.]+) gpu_cull=([0-9.]+) upload=([0-9.]+) readback=([0-9.]+) visible=([0-9]+).*/\1,\2,\3,\4,\5,\6,\7,\8,\9,\10/' >> "$OUT"
  echo "$line"
}

for m in cpu gpu gs; do
  run "$m" 100000   130
  run "$m" 300000   130
  run "$m" 1000000  130
done
for m in cpu gpu gs; do
  run "$m" 3000000  110
  run "$m" 5000000  110
done
for m in cpu gpu gs; do
  run "$m" 10000000 70
  run "$m" 20000000 60
done
echo "SWEEP DONE"
