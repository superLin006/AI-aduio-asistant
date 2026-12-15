#!/bin/sh
# 板端实时麦克风演示。
# 用法:
#   sh mic_demo.sh                 # cpu，按 Ctrl-C 结束
#   PROVIDER=rknn sh mic_demo.sh   # NPU
#   MIC_DEV=plughw:3,0 sh mic_demo.sh
#   DURATION=10 sh mic_demo.sh     # 录 10 秒自动结束
set -u

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$DIR"

PROVIDER=${PROVIDER:-cpu}
MIC_DEV=${MIC_DEV:-plughw:2,0}
DURATION=${DURATION:-0}
GAIN_DB=${GAIN_DB:-0}
KEYWORDS=${KEYWORDS:-$DIR/keywords_xiaohui.txt}

case "$PROVIDER" in
  cpu) MODEL_DIR=$DIR/models/onnx; THREADS=2 ;;
  rknn) MODEL_DIR=$DIR/models/rknn; THREADS=1 ;;
  *) echo "PROVIDER 只支持 cpu / rknn" >&2; exit 2 ;;
esac

command -v arecord >/dev/null 2>&1 || {
  echo "缺少 arecord；可改用 WAV 模式:" >&2
  echo "  ./bin/kws_demo --provider $PROVIDER --model-dir $MODEL_DIR --wav wavs/wake/xiaoxiao_1.wav" >&2
  exit 1
}

echo "麦克风: $MIC_DEV  provider: $PROVIDER  gain: +${GAIN_DB} dB  keywords: $(basename "$KEYWORDS")（Ctrl-C 结束）"
if [ "$DURATION" -gt 0 ] && command -v timeout >/dev/null 2>&1; then
  timeout "$DURATION" arecord -q -D "$MIC_DEV" -f S16_LE -r 16000 -c 1 -t raw
else
  arecord -q -D "$MIC_DEV" -f S16_LE -r 16000 -c 1 -t raw
fi | LD_LIBRARY_PATH="$DIR/lib" "$DIR/bin/kws_demo" --stdin --provider "$PROVIDER" \
      --model-dir "$MODEL_DIR" --threads "$THREADS" --gain-db "$GAIN_DB" \
      --keywords "$KEYWORDS"
