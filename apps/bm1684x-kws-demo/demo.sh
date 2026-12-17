#!/bin/sh
# 板端离线验收：每个关键词的 TTS 音频应命中对应 id，负样本不应触发。
# 用法: sh demo.sh
set -u

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$DIR"

BIN=$DIR/bin/keyword_demo
[ -x "$BIN" ] || { echo "缺少 $BIN" >&2; exit 1; }
[ -d "$DIR/wavs/keywords" ] || { echo "缺少 wavs/keywords" >&2; exit 1; }
[ -d "$DIR/models/onnx" ] || { echo "缺少 models/onnx" >&2; exit 1; }

IDS="wake_xiaohui light_on light_off alarm"
THREADS=${THREADS:-2}
GAIN_DB=${GAIN_DB:-0}

run_one() {
  LD_LIBRARY_PATH="$DIR/lib" "$BIN" --model-dir "$DIR/models/onnx" \
    --threads "$THREADS" --gain-db "$GAIN_DB" "$@"
}

echo "===== keyword demo (CPU) ====="
total=0
pass=0
for id in $IDS; do
  for w in "$DIR"/wavs/keywords/"$id"/*.wav; do
    [ -f "$w" ] || continue
    total=$((total + 1))
    out=$(run_one --wav "$w" 2>/dev/null) || true
    hit_ids=$(printf '%s\n' "$out" | sed -n 's/.* hits=\([^ ]*\).*/\1/p' | tail -n 1)
    if printf '%s\n' "$out" | grep -q "\[DETECT\] id=$id " && [ "$hit_ids" = "$id" ]; then
      pass=$((pass + 1))
      printf '  OK   %-14s %s\n' "$id" "$(basename "$w")"
    else
      hits=$(printf '%s\n' "$out" | sed -n 's/.* detections=\([0-9][0-9]*\) hits=\([^ ]*\).*/detections=\1 hits=\2/p' | tail -n 1)
      printf '  MISS %-14s %s (%s)\n' "$id" "$(basename "$w")" "${hits:-no summary} (expected hits=$id)"
    fi
  done
done

neg_total=0
false_hits=0
for w in "$DIR"/wavs/negative/*.wav; do
  [ -f "$w" ] || continue
  neg_total=$((neg_total + 1))
  out=$(run_one --wav "$w" 2>/dev/null) || true
  n=$(printf '%s\n' "$out" | sed -n 's/.* detections=\([0-9][0-9]*\) .*/\1/p' | tail -n 1)
  if [ -n "$n" ] && [ "$n" -gt 0 ]; then
    false_hits=$((false_hits + 1))
    hits=$(printf '%s\n' "$out" | sed -n 's/.* hits=\([^ ]*\).*/\1/p' | tail -n 1)
    printf '  FALSE_TRIGGER %s (detections=%s hits=%s)\n' "$(basename "$w")" "$n" "$hits"
  else
    printf '  OK   negative    %s\n' "$(basename "$w")"
  fi
done

if [ "$total" -gt 0 ] && [ "$pass" -eq "$total" ] && [ "$false_hits" -eq 0 ]; then
  result=PASS
  rc=0
else
  result=FAIL
  rc=1
fi
printf 'RESULT keyword=%d/%d false_trigger=%d/%d %s\n' \
  "$pass" "$total" "$false_hits" "$neg_total" "$result"
exit $rc
