#!/bin/sh
# 交叉编译 rk-kws-demo 并组装运行包。
# 用法: sh build.sh [rk3588|rk3576]
#
# 可覆盖的环境变量:
#   SHERPA_REPO  sherpa-onnx 源码树（需含 build-rknn/install）
#   RKNN_LIB     含 include/rknn_api.h 与 lib/librknnrt.so 的目录
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_DIR=$(CDPATH= cd -- "$DIR/../.." && pwd)
PLATFORM=${1:-rk3588}
case "$PLATFORM" in
  rk3588|rk3576) ;;
  *) echo "PLATFORM 只支持 rk3588 / rk3576" >&2; exit 2 ;;
esac

SHERPA_REPO=${SHERPA_REPO:-/home/xh/itc_project/sherpa-onnx-2025-1217}
SHERPA_INSTALL=$SHERPA_REPO/build-rknn/install
RKNN_LIB=${RKNN_LIB:-/home/xh/itc_project/RK_model_zoo/rknn2/eres2netv2/cpp/3rdparty/rknn}
OUT=$DIR/build/$PLATFORM
B=$OUT/bundle

[ -f "$SHERPA_INSTALL/lib/libsherpa-onnx-c-api.so" ] || {
  echo "缺少 $SHERPA_INSTALL（先构建 sherpa RKNN 版）" >&2; exit 1; }
[ -f "$RKNN_LIB/lib/librknnrt.so" ] || {
  echo "缺少 $RKNN_LIB/lib/librknnrt.so" >&2; exit 1; }
for f in encoder.int8.onnx decoder.onnx joiner.int8.onnx tokens.txt; do
  [ -f "$DIR/models/onnx/$f" ] || { echo "缺少 models/onnx/$f（先运行 tools/prepare_models.sh）" >&2; exit 1; }
done
for f in encoder.rknn decoder.rknn joiner.rknn; do
  [ -f "$DIR/models/rknn/$PLATFORM/$f" ] || { echo "缺少 models/rknn/$PLATFORM/$f（先运行 tools/convert_kws_rknn.py）" >&2; exit 1; }
done
[ -f "$DIR/keywords_xiaohui.txt" ] || { echo "缺少 keywords_xiaohui.txt" >&2; exit 1; }
[ -d "$DIR/wavs/wake" ] || { echo "缺少 wavs/wake（先运行 tools/gen_wake_wavs.sh）" >&2; exit 1; }

echo "== 交叉编译 ($PLATFORM) =="
rm -rf "$OUT"
mkdir -p "$OUT/bin"
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$DIR":/repo \
  -v "$SHERPA_REPO":/sherpa-repo:ro \
  -v "$RKNN_LIB":/rknn:ro \
  -w /repo \
  sophon-cross-build:latest sh -c '
    set -eu
    COMMON="-O2 -std=gnu11 -Wall -I/sherpa-repo/build-rknn/install/include"
    LIBS="-L/sherpa-repo/build-rknn/install/lib -lsherpa-onnx-c-api -L/rknn/lib -lrknnrt -lpthread -ldl -lm -Wl,--allow-shlib-undefined -Wl,-rpath,\$ORIGIN/../lib"
    aarch64-linux-gnu-gcc $COMMON src/kws_demo.c -o build/'"$PLATFORM"'/bin/kws_demo $LIBS
    aarch64-linux-gnu-gcc $COMMON packaging/kws_c_api_example.c -o build/'"$PLATFORM"'/bin/kws_api_demo $LIBS
    file build/'"$PLATFORM"'/bin/kws_demo build/'"$PLATFORM"'/bin/kws_api_demo
  '

echo "== 组装运行包 =="
mkdir -p "$B/bin" "$B/lib" "$B/include" "$B/models/onnx" "$B/models/rknn" \
  "$B/wavs" "$B/sdk_example"
cp "$OUT"/bin/kws_demo "$OUT"/bin/kws_api_demo "$B/bin/"
cp "$SHERPA_INSTALL"/lib/libsherpa-onnx-c-api.so "$SHERPA_INSTALL"/lib/libonnxruntime.so "$B/lib/"
cp "$RKNN_LIB"/lib/librknnrt.so "$B/lib/"
cp -R "$SHERPA_INSTALL"/include/sherpa-onnx "$B/include/"
cp "$DIR"/models/onnx/* "$B/models/onnx/"
cp "$DIR"/models/rknn/"$PLATFORM"/*.rknn "$B/models/rknn/"
cp "$DIR"/models/onnx/tokens.txt "$B/models/rknn/tokens.txt"
cp -R "$DIR"/wavs/. "$B/wavs/"
cp "$DIR/keywords_xiaohui.txt" "$B/"
cp "$DIR/demo.sh" "$DIR/mic_demo.sh" "$B/"
cp "$DIR/packaging/kws_c_api_example.c" "$B/sdk_example/"
mv "$B/bin/kws_api_demo" "$B/sdk_example/kws_api_demo"
chmod +x "$B/bin/kws_demo" "$B/demo.sh" "$B/mic_demo.sh" "$B/sdk_example/kws_api_demo"

du -sh "$B"
echo "BUNDLE_DONE $B"
