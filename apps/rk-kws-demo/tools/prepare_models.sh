#!/bin/sh
# 下载小慧 KWS 的 ONNX 模型（CPU 推理 + RKNN 转换源）。
# 模型来自 ModelScope: pkufool/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
REPO_DIR=$(CDPATH= cd -- "$DIR/../.." && pwd)
BASE=${MODELSCOPE_BASE:-https://www.modelscope.cn/models/pkufool/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01/resolve/master}
PREFIX=epoch-12-avg-2-chunk-16-left-64

mkdir -p "$DIR/models/onnx" "$DIR/models/onnx_fp32"

fetch() {
  url=$1
  dst=$2
  if [ -s "$dst" ]; then
    echo "已存在 $dst"
    return
  fi
  echo "下载 $(basename "$dst")"
  curl -fL --retry 3 --connect-timeout 15 "$BASE/$url" -o "$dst.tmp"
  mv "$dst.tmp" "$dst"
}

fetch "encoder-$PREFIX.int8.onnx" "$DIR/models/onnx/encoder.int8.onnx"
fetch "decoder-$PREFIX.onnx" "$DIR/models/onnx/decoder.onnx"
fetch "joiner-$PREFIX.int8.onnx" "$DIR/models/onnx/joiner.int8.onnx"
fetch "tokens.txt" "$DIR/models/onnx/tokens.txt"

fetch "encoder-$PREFIX.onnx" "$DIR/models/onnx_fp32/encoder.onnx"
fetch "decoder-$PREFIX.onnx" "$DIR/models/onnx_fp32/decoder.onnx"
fetch "joiner-$PREFIX.onnx" "$DIR/models/onnx_fp32/joiner.onnx"

mkdir -p "$DIR/wavs/negative"
for i in 0 1 2 3 4 5 6; do
  fetch "test_wavs/$i.wav" "$DIR/wavs/negative/speech_$i.wav"
done

if [ -f "$REPO_DIR/assets/configs/kws/keywords_xiaohui.txt" ]; then
  cp "$REPO_DIR/assets/configs/kws/keywords_xiaohui.txt" "$DIR/keywords_xiaohui.txt"
else
  printf 'x iǎo h uì @小慧\n' > "$DIR/keywords_xiaohui.txt"
fi

ls -lh "$DIR/models/onnx" "$DIR/models/onnx_fp32" "$DIR/keywords_xiaohui.txt"
echo MODELS_READY
