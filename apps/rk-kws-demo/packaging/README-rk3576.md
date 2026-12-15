# RK3576 小慧语音唤醒 Demo

面向 RK3576（aarch64 Linux）的离线语音唤醒演示。麦克风或 WAV 输入 16 kHz
PCM，sherpa-onnx Zipformer KWS 检出“小慧”，支持 **CPU 与 RKNPU 两种推理模式**。

**状态：代码与运行库同 RK3588 包；RKNN 模型已按 `rk3576` 目标平台预转换，
但当前没有 RK3576 板卡，尚未做硬件实测。** 首次上板请先跑 CPU 模式确认
基础链路，再验证 RKNN。

## 包内容

```text
rk3576-kws-demo/
├── bin/kws_demo                   命令行 demo（WAV / stdin 麦克风）
├── lib/
│   ├── libsherpa-onnx-c-api.so    sherpa-onnx C API
│   ├── libonnxruntime.so          ONNX Runtime（CPU 模式）
│   └── librknnrt.so               RKNN Runtime 2.3.2（RKNN 模式）
├── include/sherpa-onnx/c-api/c-api.h
├── models/
│   ├── onnx/                      CPU 模型（encoder int8 / decoder fp32 / joiner int8）
│   └── rknn/                      RK3576 RKNN 模型（encoder/decoder/joiner）
├── wavs/
│   ├── wake/                      16 条“小慧”TTS 验收音频（4 音色 × 4 句式）
│   └── negative/                  8 条非唤醒负样本（7 段中文语音 + 1 秒静音）
├── keywords_xiaohui.txt           唤醒词配置
├── demo.sh                        离线验收（唤醒 + 误触发）
├── mic_demo.sh                    实时麦克风演示
├── sdk_example/
│   ├── kws_c_api_example.c        C API 集成示例源码
│   └── kws_api_demo               已编译的示例程序
├── SHA256SUMS
├── THIRD_PARTY_NOTICES.md
└── README.md
```

## 首次上板检查

```sh
uname -m                      # 应为 aarch64
ldd --version | head -1       # 应 >= 2.31
arecord -l                    # 查麦克风采集卡
cat /sys/kernel/debug/rknpu/version   # RKNN 模式需要 RKNPU2 驱动
```

然后：

```sh
# 1) 先验证 CPU 模式（不依赖 NPU）
sh demo.sh cpu

# 2) 再验证 NPU 模式
sh demo.sh rknn
```

预期 CPU 模式 16/16 唤醒、0/8 误触发（与 RK3588 包同一套模型/代码）。
RKNN 模式若报模型加载或初始化失败，通常是板端 RKNPU 驱动/`librknnrt` 版本
不匹配：可用板端自带的 `librknnrt.so` 替换包内版本，或按下方“模型再生成”
用目标板对应版本的 rknn-toolkit2 重新转换；CPU 模式不受影响。

## 快速开始

```sh
# BusyBox 板若 tar 不支持 -z：
# gzip -dc rk3576-kws-demo.tar.gz | tar -xf -
tar -xzf rk3576-kws-demo.tar.gz
cd rk3576-kws-demo

sh demo.sh both

# 单条 WAV
LD_LIBRARY_PATH=lib ./bin/kws_demo --provider cpu \
  --model-dir models/onnx --wav wavs/wake/xiaoxiao_1.wav
LD_LIBRARY_PATH=lib ./bin/kws_demo --provider rknn \
  --model-dir models/rknn --wav wavs/wake/xiaoxiao_1.wav

# 实时麦克风
PROVIDER=cpu MIC_DEV=plughw:2,0 sh mic_demo.sh
```

输出示例：

```text
READY provider=cpu ... init_ms=1476.5 mode=wav
DETECT keyword=小慧 at=1.20s json={"keyword":"小慧",...}
SUMMARY provider=cpu ... dur_s=1.44 detections=1 elapsed_ms=55.1 rtf=0.0383
```

## 两种推理模式

| | CPU | RKNN |
|---|---|---|
| 模型 | `models/onnx` | `models/rknn` |
| 依赖 | ONNX Runtime（包内） | RKNPU2 驱动 + 包内 `librknnrt.so` 2.3.2 |
| 适用 | 默认、低延迟、无 NPU 依赖 | 需要走 NPU 的演示/集成 |

- RK3588 实测：CPU RTF≈0.04，RKNN RTF≈0.20（3.3M 小模型，NPU 每块
  context 复制/销毁开销较大）。RK3576 的数值待上板实测；建议默认 CPU。
- RKNN 模型是 **RK3576 目标平台**专用，不能与 RK3588 包混用。

## 板卡要求

- aarch64 Linux，glibc ≥ 2.31（包内二进制按 2.31 交叉编译）。
- RKNN 模式：RK3576 + RKNPU2；包内 `librknnrt.so` 为 2.3.2。若板端驱动/
  运行库版本不同导致 RKNN 初始化失败，改用 CPU 模式或替换运行库。
- 音频：16 kHz、单声道、16-bit PCM；麦克风用 `arecord` 的 raw 输出。

## 修改唤醒词

编辑 `keywords_xiaohui.txt`，每行一个关键词，格式为 sherpa-onnx KWS token：

```text
x iǎo h uì @小慧
```

token 必须来自 `models/onnx/tokens.txt` 的音素表；更换成模型未覆盖的发音
时检出率会下降。修改后 `demo.sh` 会自动使用包根目录的文件。

## C API 集成

包内 `sdk_example/kws_c_api_example.c` 是最小集成示例（创建 spotter → 建流 →
喂 PCM → 取结果），预编译程序为 `sdk_example/kws_api_demo`：

```sh
LD_LIBRARY_PATH=lib ./sdk_example/kws_api_demo --provider cpu \
  --model-dir models/onnx --keywords keywords_xiaohui.txt \
  --wav wavs/wake/xiaoxiao_1.wav
```

自行编译：

```sh
gcc sdk_example/kws_c_api_example.c -I include -L lib -lsherpa-onnx-c-api \
  -Wl,-rpath,'$ORIGIN/../lib' -o sdk_example/kws_api_demo
```

关键接口：`SherpaOnnxCreateKeywordSpotter` / `SherpaOnnxCreateKeywordStream` /
`SherpaOnnxOnlineStreamAcceptWaveform` / `SherpaOnnxIsKeywordStreamReady` /
`SherpaOnnxDecodeKeywordStream` / `SherpaOnnxGetKeywordResult` /
`SherpaOnnxResetKeywordStream`。

## 模型说明与再生成

- 唤醒模型：`sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01`
  （ModelScope `pkufool/...`），encoder/joiner INT8、decoder FP32。
- RKNN：rknn-toolkit2 **2.3.2**、`target_platform=rk3576`、fp16、不量化；
  encoder 保留 `T=45`、`decode_chunk_len=32` 等 sherpa metadata，decoder
  输入保留 int64。
- 再生成脚本在源工程 `apps/rk-kws-demo/tools/`（需 fp32 ONNX 与 rknn232 环境）。
  若 RK3576 板端 runtime 版本较新，建议用对应版本的 toolkit 重转后再替换
  `models/rknn`。

## 已知限制

1. **RK3576 未实测**：代码/运行库与已验收的 RK3588 包同源，但 RKNN 模型
   需要首板验证；CPU 模式可先作为可靠兜底。
2. 验收音频为 **TTS 合成**，用于功能验收；真实环境唤醒率/误唤醒率需现场录音复测。
3. 测试板未接麦克风（采集链路能开、录到静音）；`mic_demo.sh` 的实时链路
   已打通，接上麦克风后可直接演示。
4. 包内二进制动态链接 glibc，目标板需 ≥ 2.31。

## 第三方组件

见 `THIRD_PARTY_NOTICES.md`（sherpa-onnx / ONNX Runtime / RKNN Runtime / 唤醒模型）。

## 校验

```sh
sha256sum -c SHA256SUMS
```
