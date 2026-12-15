#!/bin/sh
# 生成“小慧”TTS 验收音频（4 音色 × 4 句式）与 1 秒静音负样本。
# 需要联网（Microsoft edge-tts）与 ffmpeg。
# ffmpeg 可用 FFMPEG=/path/to/ffmpeg 覆盖。
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
VENV=${VENV:-/tmp/kws_tts_venv}
FFMPEG=${FFMPEG:-$(command -v ffmpeg || true)}
[ -n "$FFMPEG" ] || { echo "缺少 ffmpeg（可 export FFMPEG=/path/to/ffmpeg）" >&2; exit 1; }

if [ ! -x "$VENV/bin/edge-tts" ]; then
  python3 -m venv "$VENV"
  "$VENV/bin/pip" install -q edge-tts
fi

mkdir -p "$DIR/wavs/wake" "$DIR/wavs/negative"
i=0
for voice in Xiaoxiao Yunxi Yunjian Xiaoyi; do
  n=0
  for text in "小慧" "小慧，小慧" "你好，小慧" "小慧，打开空调"; do
    n=$((n + 1))
    i=$((i + 1))
    base=$(printf '%s_%d' "$(printf '%s' "$voice" | tr 'A-Z' 'a-z')" "$n")
    "$VENV/bin/edge-tts" --voice "zh-CN-${voice}Neural" --rate=-10% \
      --text "$text" --write-media "/tmp/kws_tts_${i}.mp3" >/dev/null 2>&1
    "$FFMPEG" -y -loglevel error -i "/tmp/kws_tts_${i}.mp3" \
      -ar 16000 -ac 1 -sample_fmt s16 "$DIR/wavs/wake/${base}.wav"
    rm -f "/tmp/kws_tts_${i}.mp3"
  done
done

"$FFMPEG" -y -loglevel error -f lavfi -i anullsrc=r=16000:cl=mono -t 1 \
  -c:a pcm_s16le "$DIR/wavs/negative/silence_1s.wav"

ls -lh "$DIR/wavs/wake" "$DIR/wavs/negative"
echo WAVS_READY
