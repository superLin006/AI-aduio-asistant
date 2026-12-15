#!/bin/sh
# 板端离线验收：16 条“小慧”唤醒 + 8 条非唤醒负样本。
# 用法: sh demo.sh [cpu|rknn|both]
set -u

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$DIR"

PROVIDER_ARG=${1:-both}
case "$PROVIDER_ARG" in
  both) PROVIDERS="cpu rknn" ;;
  cpu|rknn) PROVIDERS=$PROVIDER_ARG ;;
  *) echo "用法: sh demo.sh [cpu|rknn|both]" >&2; exit 2 ;;
esac

BIN=$DIR/bin/kws_demo
[ -x "$BIN" ] || { echo "缺少 $BIN" >&2; exit 1; }
[ -d "$DIR/wavs/wake" ] || { echo "缺少 wavs/wake" >&2; exit 1; }

overall=0
for p in $PROVIDERS; do
  case "$p" in
    cpu) MODEL_DIR=$DIR/models/onnx; THREADS=2 ;;
    rknn) MODEL_DIR=$DIR/models/rknn; THREADS=1 ;;
  esac
  if [ ! -d "$MODEL_DIR" ]; then
    echo "===== provider=$p ====="
    echo "SKIP 模型目录不存在: $MODEL_DIR"
    overall=1
    continue
  fi

  echo "===== provider=$p ====="
  total=0; pass=0
  for w in "$DIR"/wavs/wake/*.wav; do
    [ -f "$w" ] || continue
    total=$((total + 1))
    out=$(LD_LIBRARY_PATH="$DIR/lib" "$BIN" --provider "$p" --model-dir "$MODEL_DIR" \
          --threads "$THREADS" --keywords "$DIR/keywords_xiaohui.txt" --wav "$w" 2>/dev/null) || true
    n=$(printf '%s\n' "$out" | sed -n 's/.*detections=\([0-9][0-9]*\).*/\1/p' | tail -n 1)
    if [ -n "$n" ] && [ "$n" -gt 0 ]; then
      pass=$((pass + 1))
      printf '  OK   %s\n' "$(basename "$w")"
    else
      printf '  MISS %s\n' "$(basename "$w")"
    fi
  done

  neg_total=0; false_hits=0
  for w in "$DIR"/wavs/negative/*.wav; do
    [ -f "$w" ] || continue
    neg_total=$((neg_total + 1))
    out=$(LD_LIBRARY_PATH="$DIR/lib" "$BIN" --provider "$p" --model-dir "$MODEL_DIR" \
          --threads "$THREADS" --keywords "$DIR/keywords_xiaohui.txt" --wav "$w" 2>/dev/null) || true
    n=$(printf '%s\n' "$out" | sed -n 's/.*detections=\([0-9][0-9]*\).*/\1/p' | tail -n 1)
    if [ -n "$n" ] && [ "$n" -gt 0 ]; then
      false_hits=$((false_hits + 1))
      printf '  FALSE_TRIGGER %s (detections=%s)\n' "$(basename "$w")" "$n"
    else
      printf '  OK   %s\n' "$(basename "$w")"
    fi
  done

  if [ "$total" -gt 0 ] && [ "$pass" -eq "$total" ] && [ "$false_hits" -eq 0 ]; then
    result=PASS
  else
    result=FAIL
    overall=1
    if [ "$p" = rknn ] && [ "$pass" -eq 0 ]; then
      echo "  提示: RKNN 不可用时请检查板端 RKNPU 驱动/librknnrt，或改用 PROVIDER=cpu。"
    fi
  fi
  printf 'RESULT provider=%s wake=%d/%d false_trigger=%d/%d %s\n' \
    "$p" "$pass" "$total" "$false_hits" "$neg_total" "$result"
done

exit $overall
