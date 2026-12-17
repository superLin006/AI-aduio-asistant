#!/bin/sh
# 板端实时麦克风演示（CPU 推理）。
# 用法:
#   sh mic_demo.sh                 # 默认 MIC_DEV=plughw:0,0，按 Ctrl-C 结束
#   MIC_DEV=plughw:1,0 sh mic_demo.sh
#   DURATION=10 sh mic_demo.sh     # 录 10 秒自动结束
#   GAIN_DB=20 sh mic_demo.sh      # 麦克风偏轻时加固定增益
set -u

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$DIR"

MIC_DEV=${MIC_DEV:-plughw:0,0}
DURATION=${DURATION:-0}
GAIN_DB=${GAIN_DB:-0}
THREADS=${THREADS:-2}

command -v arecord >/dev/null 2>&1 || {
  echo "缺少 arecord；可改用 WAV 模式:" >&2
  echo "  ./bin/keyword_demo --model-dir models/onnx --wav wavs/keywords/light_on/xiaoxiao_1.wav" >&2
  exit 1
}

echo "麦克风: $MIC_DEV  provider: cpu  gain: +${GAIN_DB} dB（Ctrl-C 结束）"
if [ "$DURATION" -gt 0 ] && command -v timeout >/dev/null 2>&1; then
  timeout "$DURATION" arecord -q -D "$MIC_DEV" -f S16_LE -r 16000 -c 1 -t raw
else
  arecord -q -D "$MIC_DEV" -f S16_LE -r 16000 -c 1 -t raw
fi | LD_LIBRARY_PATH="$DIR/lib" "$DIR/bin/keyword_demo" --stdin \
      --model-dir "$DIR/models/onnx" --threads "$THREADS" --gain-db "$GAIN_DB"
