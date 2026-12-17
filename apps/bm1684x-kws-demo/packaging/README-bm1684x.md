# BM1684X 语音关键词触发 SDK Demo（CPU 推理）

面向 BM1684X（aarch64 Linux）的多关键词触发基础设施与 SDK 示例。麦克风或 WAV
输入 16 kHz PCM，sherpa-onnx Zipformer KWS 在 **CPU（ONNX Runtime）** 上推理；
命中后在控制台输出触发的关键词 id 与文本，并通过回调交给应用侧执行业务动作。

**状态：已在 BM1684X 开发板实测（2026-12-15）。**

## 包内容

```text
bm1684x-kws-demo/
├── bin/keyword_demo               示例程序（注册 4 个测试关键词 + 业务回调）
├── lib/
│   ├── libbmkws.so                关键词检测 SDK（KeywordDetector）
│   ├── libsherpa-onnx-cxx-api.so  sherpa-onnx C++ API
│   ├── libsherpa-onnx-c-api.so    sherpa-onnx C API
│   └── libonnxruntime.so          ONNX Runtime（CPU）
├── include/keyword_detector.h     SDK 公共头文件
├── models/onnx/                   KWS ONNX 模型（encoder int8 / decoder fp32 / joiner int8 / tokens）
├── wavs/
│   ├── keywords/<id>/             4 个关键词 × 3 音色 TTS 验收音频
│   └── negative/                  8 条负样本（7 段中文语音 + 1 秒静音）
├── sdk_example/
│   ├── keyword_demo.cpp           完整示例源码（与 bin/keyword_demo 对应）
│   ├── minimal_example.cpp        最小 SDK 接入示例源码
│   └── keyword_register_example   已编译的最小示例（注册 2 个关键词回调）
├── demo.sh                        板端离线验收
├── mic_demo.sh                    实时麦克风演示（arecord | stdin）
├── SHA256SUMS
├── THIRD_PARTY_NOTICES.md
└── README.md
```

## 快速开始

```sh
tar -xzf bm1684x-kws-demo.tar.gz
cd bm1684x-kws-demo

# 离线验收（4 个关键词 × 3 音色 + 8 条负样本）
sh demo.sh

# 单条 WAV
./bin/keyword_demo --model-dir models/onnx \
  --wav wavs/keywords/light_on/xiaoxiao_1.wav

# 实时麦克风（先 arecord -l 查采集设备）
MIC_DEV=plughw:0,0 sh mic_demo.sh
```

输出示例：

```text
READY provider=cpu model_dir=models/onnx keywords=4 threads=2 gain_db=0.0 chunk_ms=100 mode=wav init_ms=4461.7
[DETECT] id=alarm keyword=开始报警 at=1.50s start=0.00s
[ACTION] id=alarm -> 模拟业务：触发报警
SUMMARY provider=cpu mode=wav wav=wavs/keywords/alarm/xiaoxiao_1.wav gain_db=0.0 dur_s=2.60 detections=1 hits=alarm elapsed_ms=289.8 rtf=0.1115
```

## 测试关键词

| 应用标识 `id` | 显示文本 | 关键词行（sherpa-onnx KWS token） |
|---|---|---|
| `wake_xiaohui` | 小慧小慧 | `x iǎo h uì x iǎo h uì @小慧小慧` |
| `light_on` | 打开灯光 | `d ǎ k āi d ēng g uāng @打开灯光` |
| `light_off` | 关闭灯光 | `g uān b ì d ēng g uāng @关闭灯光` |
| `alarm` | 开始报警 | `k āi sh ǐ b ào j ǐng @开始报警` |

修改或增加关键词：编辑 `sdk_example/keyword_demo.cpp` 中的 `RegisterKeyword(...)`
调用（token 必须来自 `models/onnx/tokens.txt`），并在源工程执行 `sh build.sh`。

## 接入方式（SDK）

头文件 `include/keyword_detector.h`，动态库 `lib/libbmkws.so`。应用侧只需注册
关键词与业务回调：

```cpp
#include "keyword_detector.h"

bm_kws::DetectorConfig config;
config.model_dir = "models/onnx";
config.num_threads = 2;

bm_kws::KeywordDetector detector(config);

detector.RegisterKeyword(
    "light_on", "d ǎ k āi d ēng g uāng @打开灯光",
    [](const bm_kws::KeywordEvent &event) {
      // 业务代码：event.id == "light_on" 时执行打开灯光动作
    });

detector.RegisterKeyword(
    "alarm", "k āi sh ǐ b ào j ǐng @开始报警",
    [](const bm_kws::KeywordEvent &event) {
      // 业务代码：event.id == "alarm" 时执行报警动作
    });

detector.Start();
detector.FeedPcm16(pcm16_samples, sample_count);   // 16 kHz 单声道 int16
// 或 float：detector.FeedAudio(samples, count, 16000);
detector.Flush();                                  // 音频流结束，处理尾部数据
```

`KeywordEvent`：`id`（应用标识）、`keyword`（显示文本）、`keyword_line`、
`time_seconds`（触发时音频时间）、`start_time_seconds`、`json`（sherpa 原始结果）。

最简可运行接入代码见 `sdk_example/minimal_example.cpp`（已编译为
`sdk_example/keyword_register_example`，读取 stdin 的 16 kHz s16le PCM）：

```sh
cat raw_16k_s16le.pcm | ./sdk_example/keyword_register_example models/onnx
```

自行编译示例（在包根目录执行，输出路径决定 rpath 中的 `$ORIGIN/../lib`）：

```sh
# 命令行 demo -> bin/keyword_demo
g++ -std=c++17 -I include sdk_example/keyword_demo.cpp \
  -L lib -lbmkws -Wl,-rpath,'$ORIGIN/../lib' -o bin/keyword_demo

# 最小示例 -> sdk_example/keyword_register_example
g++ -std=c++17 -I include sdk_example/minimal_example.cpp \
  -L lib -lbmkws -Wl,-rpath,'$ORIGIN/../lib' -o sdk_example/keyword_register_example
```

注意事项：

- `RegisterKeyword` 必须在 `Start()` 前调用；`id` 和显示名都不能重复。
- 仅支持 16 kHz 单声道 PCM；固定增益通过 `config.gain_db`（0–40 dB）配置。
- 音频流结束时调用 `Flush()` 补齐不足一块（默认 100 ms）的尾部数据。
- 回调在喂音频的线程同步执行，不要在回调里长时间阻塞。
- 模型加载约 4.4 s/进程，长期运行请复用同一个 `KeywordDetector` 实例。

## 板卡要求

- aarch64 Linux，glibc ≥ 2.31（包内二进制按 Ubuntu 20.04 / glibc 2.31 交叉编译）。
- 纯 CPU 推理，仅依赖包内 `lib/` 下的 sherpa-onnx / ONNX Runtime，无需 Sophon
  TPU 驱动或 NPU 运行库；二进制通过 RPATH 自动查找 `lib/`。
- 音频：16 kHz、单声道、16-bit PCM；麦克风用 `arecord` 的 raw 输出。

## 板端实测（BM1684X，2026-12-15）

| 项目 | 结果 |
|---|---|
| 关键词音频（4 关键词 × 3 音色） | **12/12** 命中且只命中对应 `id` |
| 负样本（7 段中文语音 + 1 秒静音） | **0/8** 误触发 |
| 推理 | CPU（ONNX Runtime，`provider=cpu`，2 线程） |
| 模型加载 + 4 关键词初始化 | 约 4.46 s |
| 流式推理 RTF（2 线程） | 约 0.11（2.5–3.4 s 音频耗时 0.29–0.41 s） |
| stdin 裸 PCM 模式 | 通过（命中 `light_on`） |
| 板卡 | BM1684X，8 核，Ubuntu 20.04，glibc 2.31 |

## 已知限制

1. 本版本仅 **CPU 推理**，未接入 Sophon TPU/NPU 路径。
2. 验收音频为 TTS 合成；真实环境唤醒率/误唤醒率需用现场录音复测。
3. 实测用的 BM1684X 板卡未接采集声卡（`/dev/snd` 只有 timer，无 `arecord`），
   `mic_demo.sh` 的麦克风实时路径未实机验证，仅验证了 stdin 裸 PCM 模式。
4. 关键词 token 受 `models/onnx/tokens.txt` 音素表限制，模型未覆盖的发音会降低检出率。
5. 仅提供固定增益，不含 AGC；麦克风音量偏低时可加 `GAIN_DB=20` 测试。
