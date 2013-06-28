#!/usr/bin/env bash
# Cull-only sweep: 500k .. 50M cubes, CPU loop vs GS + blocking readback.
set -u
cd /c/workspace/projects/frustrum_culling || exit 1
OUT=report/cull_only.csv
: > "$OUT"
echo "mode,cubes,frames,test_ms,readback_ms,visible" >> "$OUT"

run() { # $1=mode $2=count $3=frames
  line=$(./build/frustrum_culling_cpp.exe --count "$2" --mode "$1" --cull-only --frames "$3" 2>/dev/null | grep '^CULLBENCH')
  if [ -z "$line" ]; then echo "$1,$2,FAILED" >> "$OUT"; return; fi
  echo "$line" | sed -E 's/^CULLBENCH mode=([^ ]+) +cubes=([0-9]+) frames=([0-9]+) test_ms=([0-9.]+) readback_ms=([0-9.]+) visible=([0-9]+).*/\1,\2,\3,\4,\5,\6/' >> "$OUT"
  echo "$line"
}

for m in cpu gs; do
  run "$m" 500000   20
  run "$m" 1000000  20
  run "$m" 2000000  15
  run "$m" 5000000  12
  run "$m" 10000000  8
  run "$m" 20000000  6
  run "$m" 30000000  5
  run "$m" 40000000  4
  run "$m" 50000000  3
done
echo "CULL SWEEP DONE"
