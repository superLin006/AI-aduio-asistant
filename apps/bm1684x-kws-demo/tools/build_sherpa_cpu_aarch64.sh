#!/bin/sh
# 在 sophon-cross-build 容器内构建 CPU-only aarch64 sherpa-onnx（KWS 示例依赖）。
# 复用 sherpa 仓库已有 build-rknn 的依赖源码与 ONNX Runtime 头文件/库，不联网。
#
# 用法:
#   sh tools/build_sherpa_cpu_aarch64.sh
# 可覆盖:
#   SHERPA_REPO  sherpa-onnx 源码树
#   BUILD_NAME   输出目录名（默认 build-kws-cpu-aarch64）
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
SHERPA_REPO=${SHERPA_REPO:-/home/xh/itc_project/sherpa-onnx-2025-1217}
BUILD_NAME=${BUILD_NAME:-build-kws-cpu-aarch64}
DEPS=${DEPS:-$SHERPA_REPO/build-rknn/_deps}
ORT_INCLUDE=${ORT_INCLUDE:-$SHERPA_REPO/build-rknn/_deps/onnxruntime-src/include}
ORT_LIB=${ORT_LIB:-$SHERPA_REPO/build-rknn/install/lib}

[ -f "$ORT_INCLUDE/onnxruntime_cxx_api.h" ] || {
  echo "缺少 ONNX Runtime 头文件: $ORT_INCLUDE" >&2; exit 1; }
[ -f "$ORT_LIB/libonnxruntime.so" ] || {
  echo "缺少 ONNX Runtime 库: $ORT_LIB/libonnxruntime.so" >&2; exit 1; }
[ -d "$DEPS" ] || { echo "缺少依赖源码目录: $DEPS" >&2; exit 1; }

docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$SHERPA_REPO":/workspace \
  -v "$DEPS":/deps:ro \
  -v "$ORT_INCLUDE":/ort-include:ro \
  -v "$ORT_LIB":/ort-lib:ro \
  -w /workspace sophon-cross-build:latest bash -c '
set -euo pipefail
source_args=()
for name in kaldi_native_fbank kaldi_decoder kaldifst openfst eigen json kissfft; do
  d="/deps/${name}-src"
  if [ -d "$d" ]; then
    var=$(printf "%s" "$name" | tr "[:lower:]" "[:upper:]")
    source_args+=("-DFETCHCONTENT_SOURCE_DIR_${var}=$d")
  fi
done
export SHERPA_ONNXRUNTIME_INCLUDE_DIR=/ort-include
export SHERPA_ONNXRUNTIME_LIB_DIR=/ort-lib
out=/workspace/'"$BUILD_NAME"'
rm -rf "$out"
cmake -S /workspace -B "$out" \
  "${source_args[@]}" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_INSTALL_PREFIX="$out/install" \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=ON \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DSHERPA_ONNX_USE_PRE_INSTALLED_ONNXRUNTIME_IF_AVAILABLE=ON \
  -DSHERPA_ONNX_ENABLE_SOPHON=OFF \
  -DSHERPA_ONNX_ENABLE_GPU=OFF \
  -DSHERPA_ONNX_ENABLE_TESTS=OFF \
  -DSHERPA_ONNX_ENABLE_PYTHON=OFF \
  -DSHERPA_ONNX_ENABLE_CHECK=OFF \
  -DSHERPA_ONNX_ENABLE_PORTAUDIO=OFF \
  -DSHERPA_ONNX_ENABLE_JNI=OFF \
  -DSHERPA_ONNX_ENABLE_C_API=ON \
  -DSHERPA_ONNX_ENABLE_WEBSOCKET=OFF \
  -DSHERPA_ONNX_ENABLE_BINARY=OFF \
  -DSHERPA_ONNX_ENABLE_TTS=OFF \
  -DSHERPA_ONNX_ENABLE_SPEAKER_DIARIZATION=OFF \
  -DSHERPA_ONNX_BUILD_C_API_EXAMPLES=OFF \
  -DCMAKE_TOOLCHAIN_FILE=/workspace/toolchains/aarch64-ubuntu2004.toolchain.cmake
cmake --build "$out" --parallel "${BUILD_JOBS:-8}"
cmake --install "$out" --strip
ls -la "$out/install/lib"
'
echo SHERPA_CPU_BUILD_DONE
