#!/bin/sh
# 交叉编译 BM1684X 关键词检测 SDK / 示例并组装运行包（CPU / ONNX Runtime）。
#
# 可覆盖的环境变量:
#   SHERPA_REPO     sherpa-onnx 源码树（需含 CPU aarch64 安装目录）
#   SHERPA_INSTALL  sherpa-onnx CPU aarch64 install（默认 build-kws-cpu-aarch64/install）
#   SHERPA_ONNX    install 目录，等价于 SHERPA_INSTALL
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SHERPA_REPO=${SHERPA_REPO:-/home/xh/itc_project/sherpa-onnx-2025-1217}
SHERPA_INSTALL=${SHERPA_INSTALL:-${SHERPA_ONNX:-$SHERPA_REPO/build-kws-cpu-aarch64/install}}
OUT=$DIR/build/bm1684x
B=$OUT/bundle

[ -f "$SHERPA_INSTALL/lib/libsherpa-onnx-c-api.so" ] || {
  echo "缺少 $SHERPA_INSTALL/lib/libsherpa-onnx-c-api.so" >&2
  echo "需要先构建 CPU 版 sherpa-onnx（见 README 前置资源）" >&2
  exit 1
}
[ -f "$SHERPA_INSTALL/lib/libsherpa-onnx-cxx-api.so" ] || {
  echo "缺少 $SHERPA_INSTALL/lib/libsherpa-onnx-cxx-api.so" >&2
  exit 1
}
[ -f "$SHERPA_INSTALL/lib/libonnxruntime.so" ] || {
  echo "缺少 $SHERPA_INSTALL/lib/libonnxruntime.so" >&2
  exit 1
}
for f in encoder.int8.onnx decoder.onnx joiner.int8.onnx tokens.txt; do
  [ -f "$DIR/models/onnx/$f" ] || {
    echo "缺少 models/onnx/$f（先运行 tools/prepare_models.sh）" >&2
    exit 1
  }
done
[ -d "$DIR/wavs/keywords" ] || {
  echo "缺少 wavs/keywords（先运行 tools/gen_keyword_wavs.sh）" >&2
  exit 1
}

echo "== 交叉编译 (aarch64 / CPU) =="
rm -rf "$OUT"
mkdir -p "$OUT/bin" "$OUT/lib"
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$DIR":/repo \
  -v "$SHERPA_REPO":/sherpa-repo:ro \
  -w /repo \
  sophon-cross-build:latest sh -c '
    set -eu
    OUT=/repo/build/bm1684x
    SHERPA=/sherpa-repo/build-kws-cpu-aarch64/install
    COMMON="-O2 -std=gnu++17 -Wall -Wextra -I/repo/include -I$SHERPA/include"
    aarch64-linux-gnu-g++ $COMMON -fPIC -shared src/keyword_detector.cpp \
      -o "$OUT/lib/libbmkws.so" \
      -L"$SHERPA/lib" -lsherpa-onnx-cxx-api -lsherpa-onnx-c-api \
      -lpthread -ldl -lm -Wl,--allow-shlib-undefined -Wl,-rpath,\$ORIGIN
    aarch64-linux-gnu-g++ $COMMON examples/keyword_demo.cpp \
      -o "$OUT/bin/keyword_demo" \
      -L"$OUT/lib" -lbmkws \
      -L"$SHERPA/lib" -lsherpa-onnx-cxx-api -lsherpa-onnx-c-api \
      -lpthread -ldl -lm -Wl,--allow-shlib-undefined -Wl,-rpath,\$ORIGIN/../lib
    aarch64-linux-gnu-g++ $COMMON examples/minimal_example.cpp \
      -o "$OUT/bin/keyword_register_example" \
      -L"$OUT/lib" -lbmkws \
      -Wl,--allow-shlib-undefined -Wl,-rpath,\$ORIGIN/../lib
    file "$OUT/bin/keyword_demo" "$OUT/bin/keyword_register_example" "$OUT/lib/libbmkws.so"
  '

echo "== 组装运行包 =="
mkdir -p "$B/bin" "$B/lib" "$B/include" "$B/models/onnx" "$B/wavs" "$B/sdk_example"
cp "$OUT/bin/keyword_demo" "$B/bin/"
cp "$OUT/bin/keyword_register_example" "$B/sdk_example/"
cp "$OUT/lib/libbmkws.so" "$B/lib/"
cp "$SHERPA_INSTALL"/lib/libsherpa-onnx-c-api.so "$SHERPA_INSTALL"/lib/libsherpa-onnx-cxx-api.so \
  "$SHERPA_INSTALL"/lib/libonnxruntime.so "$B/lib/"
cp "$DIR/include/keyword_detector.h" "$B/include/"
cp "$DIR"/models/onnx/* "$B/models/onnx/"
cp -R "$DIR"/wavs/. "$B/wavs/"
cp "$DIR/examples/keyword_demo.cpp" "$DIR/examples/minimal_example.cpp" "$B/sdk_example/"
cp "$DIR/demo.sh" "$DIR/mic_demo.sh" "$B/"
chmod +x "$B/bin/keyword_demo" "$B/sdk_example/keyword_register_example" "$B/demo.sh" "$B/mic_demo.sh"

du -sh "$B"
echo "BUNDLE_DONE $B"
