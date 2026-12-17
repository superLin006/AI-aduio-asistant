#!/bin/sh
# 生成多关键词验收音频（3 音色 × 4 个测试关键词）+ 1 秒静音负样本。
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

OUT=$DIR/wavs/keywords
mkdir -p "$OUT" "$DIR/wavs/negative"
PROXY=${PROXY:-${https_proxy:-${HTTPS_PROXY:-}}}
if [ -n "$PROXY" ]; then
  set -- --proxy "$PROXY"
else
  set --
fi
PROXY_ARGS="$*"

gen() {
  id=$1
  text=$2
  mkdir -p "$OUT/$id"
  i=0
  for voice in Xiaoxiao Yunxi Yunjian; do
    i=$((i + 1))
    base=$(printf '%s_%d' "$(printf '%s' "$voice" | tr 'A-Z' 'a-z')" "$i")
    mp3="/tmp/kws_tts_${id}_${i}.mp3"
    "$VENV/bin/edge-tts" $PROXY_ARGS --voice "zh-CN-${voice}Neural" --rate=-10% \
      --text "$text" --write-media "$mp3" >/dev/null 2>&1
    "$FFMPEG" -y -loglevel error -i "$mp3" -ar 16000 -ac 1 -sample_fmt s16 \
      -af "apad=pad_dur=0.8" "$OUT/$id/${base}.wav"
    rm -f "$mp3"
  done
}

gen wake_xiaohui "小慧，小慧"
gen light_on "打开灯光"
gen light_off "关闭灯光"
gen alarm "开始报警"

"$FFMPEG" -y -loglevel error -f lavfi -i anullsrc=r=16000:cl=mono -t 1 \
  -c:a pcm_s16le "$DIR/wavs/negative/silence_1s.wav"

ls -lh "$OUT"/* "$DIR/wavs/negative"
echo WAVS_READY
