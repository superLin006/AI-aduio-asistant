# BM1684X / Sophon 小慧语音唤醒 Demo（多关键词 / CPU 推理）

在 BM1684X（aarch64 Linux）上运行的**多关键词触发 SDK + 示例程序**：
16 kHz PCM（WAV / 标准输入 / 麦克风）经 sherpa-onnx Zipformer KWS 在 **CPU
（ONNX Runtime）** 上推理；命中后通过回调返回关键词标识（`id`、显示名、时间），
应用侧注册关键词和业务代码即可执行对应动作。

**状态：已在 BM1684X 开发板实测（2026-12-15）。**

## 目录

```text
apps/bm1684x-kws-demo/
├── README.md                    本文件
├── include/keyword_detector.h   SDK 公共头文件（KeywordDetector / KeywordEvent）
├── src/keyword_detector.cpp     SDK 实现（sherpa-onnx C++ API，CPU 推理）
├── examples/keyword_demo.cpp    示例程序：注册 4 个测试关键词 + 业务回调
├── examples/minimal_example.cpp 最小 SDK 接入示例（2 个关键词回调 + stdin PCM）
├── build.sh                     交叉编译 SDK + 示例并组装运行包
├── deploy.sh                    部署到 BM1684X 并跑离线验收
├── demo.sh                      板端离线验收（12 条关键词音频 + 8 条负样本）
├── mic_demo.sh                  实时麦克风演示（arecord | keyword_demo --stdin）
├── tools/
│   ├── prepare_models.sh        下载 ONNX 模型与负样本 WAV
│   ├── gen_keyword_wavs.sh      生成 4 个关键词 × 3 音色的 TTS 验收音频
│   └── build_sherpa_cpu_aarch64.sh  构建 CPU-only aarch64 sherpa-onnx
├── packaging/
│   ├── README-bm1684x.md        交付包 README
│   ├── THIRD_PARTY_NOTICES.md
│   └── make_delivery.sh         生成 delivery/bm1684x-kws-demo.tar.gz
├── models/                      本地模型资产（不入库；见 models/README.md）
└── wavs/                        验收音频（keywords/ 与 negative/）
```

测试关键词（`id` → 显示文本）：

| id | 关键词 | sherpa-onnx token 行 |
|---|---|---|
| `wake_xiaohui` | 小慧小慧 | `x iǎo h uì x iǎo h uì @小慧小慧` |
| `light_on` | 打开灯光 | `d ǎ k āi d ēng g uāng @打开灯光` |
| `light_off` | 关闭灯光 | `g uān b ì d ēng g uāng @关闭灯光` |
| `alarm` | 开始报警 | `k āi sh ǐ b ào j ǐng @开始报警` |

## SDK 接入方式

接入方只需要：构造检测器 → 对每个关键词调用 `RegisterKeyword(id, keywords, callback)`
→ `Start()` → 持续喂 16 kHz PCM。命中时对应回调被调用，按 `event.id` / `event.keyword`
分发业务：

```cpp
#include "keyword_detector.h"

bm_kws::DetectorConfig config;
config.model_dir = "models/onnx";   // encoder.int8.onnx / decoder.onnx / joiner.int8.onnx / tokens.txt
config.num_threads = 2;

bm_kws::KeywordDetector detector(config);

detector.RegisterKeyword(
    "light_on", "d ǎ k āi d ēng g uāng @打开灯光",
    [](const bm_kws::KeywordEvent &event) {
      // 应用侧业务代码：匹配 event.id 后执行动作
      // 例如：打开继电器 / 发 MQTT / 调用业务接口
      printf("triggered id=%s keyword=%s at=%.2fs\n",
             event.id.c_str(), event.keyword.c_str(), event.time_seconds);
    });

detector.RegisterKeyword(
    "alarm", "k āi sh ǐ b ào j ǐng @开始报警",
    [](const bm_kws::KeywordEvent &event) {
      // 另一个关键词的独立业务代码
    });

detector.Start();
// 持续喂 16 kHz 单声道 PCM：
detector.FeedPcm16(pcm16_samples, sample_count);      // int16 输入
// 或 float 输入：detector.FeedAudio(samples, count, 16000);
// 音频流结束后调用 detector.Flush(); 处理尾部不足一块的数据
```

`KeywordEvent` 字段：

- `id`：`RegisterKeyword` 传入的应用自定义标识
- `keyword`：关键词行 `@` 后的显示文本（由 sherpa 返回）
- `keyword_line`：注册时的原始关键词行
- `time_seconds`：触发时的音频时间（秒）
- `start_time_seconds`：sherpa 报告的分段起始时间
- `json`：sherpa 原始关键词结果 JSON

约束：`RegisterKeyword` 必须在 `Start()` 前调用；`id` 与显示文本均需唯一；
关键词 token 必须来自 `models/onnx/tokens.txt`；回调在喂音频的线程同步执行，
不要在回调里长时间阻塞。

完整可编译示例见 `examples/keyword_demo.cpp`（命令行 demo）和
`examples/minimal_example.cpp`（最小注册示例）；交付包内对应
`sdk_example/keyword_demo.cpp`、`sdk_example/minimal_example.cpp` 及已编译的
`sdk_example/keyword_register_example`。

## 前置资源

- sherpa-onnx CPU aarch64 安装：`/home/xh/itc_project/sherpa-onnx-2025-1217/build-kws-cpu-aarch64/install`
  （CPU-only ONNX Runtime 1.27.1；由 `tools/build_sherpa_cpu_aarch64.sh` 构建）
- 交叉编译：docker `sophon-cross-build:latest`（Ubuntu 20.04 / GCC 9.4 / glibc 2.31）
- 板卡：172.16.25.249（root / 密码见 `0_Note/board_credentials.md`，Ubuntu 20.04 aarch64）

## 准备模型与音频

```sh
sh tools/prepare_models.sh                              # ONNX 模型 + 负样本 WAV
FFMPEG=/path/to/ffmpeg sh tools/gen_keyword_wavs.sh     # 4 关键词 × 3 音色 TTS（需联网）
```

## 构建与上板

```sh
sh build.sh
BOARD_PASS=<pass> sh deploy.sh          # 部署到 ~/bm1684x_kws_demo 并运行 demo.sh
```

## 板端实测（2026-12-15，BM1684X）

| 项目 | 结果 |
|---|---|
| 关键词音频（4 关键词 × 3 音色） | **12/12** 命中且只命中对应 `id` |
| 负样本（7 段中文语音 + 1 s 静音） | **0/8** 误触发 |
| 推理模式 | CPU（ONNX Runtime 1.27.1，`provider=cpu`，2 线程） |
| 模型加载 + 4 关键词初始化 | 约 4.46 s |
| 流式推理 RTF（2 线程） | 约 0.11（2.5–3.4 s 音频耗时 0.29–0.41 s） |
| stdin 裸 PCM 模式 | 通过（`cat raw.pcm \| keyword_demo --stdin` 命中 `light_on`） |

- 板卡为 172.16.25.249（BM1684X，8 核，Ubuntu 20.04，glibc 2.31）；包内二进制
  通过 RPATH 加载 `lib/`，无需额外 `LD_LIBRARY_PATH`。
- 测试板没有采集声卡/麦克风（`/dev/snd` 只有 timer，无 `arecord`），实时麦克风
  路径（`mic_demo.sh` / `--stdin`）只验证了 stdin 喂 PCM，未做实机拾音验证。

## 交付打包

```sh
sh build.sh && sh packaging/make_delivery.sh
```

产物在 `delivery/`（gitignored）：`delivery/bm1684x-kws-demo.tar.gz`，包内自带
README、bin、lib、include、模型、验收音频、脚本、示例源码与 `SHA256SUMS`。

## 已知限制

1. 本版本仅提供 **CPU 推理**（`provider=cpu`），未接入 Sophon TPU/NPU 路径。
2. 验收音频为 TTS 合成，用于功能验收；真实现场唤醒率/误唤醒率需用现场录音复测。
3. 模型加载约 4.4 s/进程，产品中应复用同一个 `KeywordDetector` 实例持续送流。
4. 关键词 token 受 `tokens.txt` 音素表限制，新词需确认每个 token 都存在。
5. 提供固定输入增益 `gain_db`（0–40 dB），不含 AGC；麦克风偏轻时先试 20。
