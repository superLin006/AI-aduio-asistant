# RK3588 / RK3576 小慧语音唤醒 Demo（独立工程）

一个源码工程产出两个平台的交付包：

```text
CPU：WAV/麦克风 16 kHz PCM -> sherpa-onnx Zipformer KWS -> 检出“小慧”
RKNN：同一套模型转 RKNN -> RK3588 / RK3576 内置 NPU
```

交付包：`delivery/rk3588-kws-demo.tar.gz`（已实测）、
`delivery/rk3576-kws-demo.tar.gz`（无板卡，模型已预转、未实测）。

## 目录

```text
apps/rk-kws-demo/
├── README.md                    本文件
├── build.sh                     交叉编译 + 组装运行包（rk3588|rk3576）
├── deploy.sh                    一键部署并跑板端验收
├── demo.sh                      板端离线验收（16 唤醒 + 8 负样本）
├── mic_demo.sh                  板端实时麦克风演示
├── src/kws_demo.c               命令行 demo（CPU/RKNN、WAV/stdin）
├── packaging/
│   ├── kws_c_api_example.c      C API 最小集成示例
│   ├── README-rk3588.md         交付包 README（实测版）
│   ├── README-rk3576.md         交付包 README（未实测说明版）
│   └── make_delivery.sh         生成自包含交付包 + SHA256SUMS
├── tools/
│   ├── prepare_models.sh        下载 ONNX 模型与负样本 WAV
│   ├── convert_kws_rknn.py      ONNX -> RKNN（rk3588/rk3576）
│   └── gen_wake_wavs.sh         生成 16 条“小慧”TTS 验收音频
├── models/                      本地模型资产（不入库；见 models/README.md）
└── wavs/                        验收音频（wake/ 与 negative/）
```

## 前置资源

- sherpa-onnx RKNN 版安装：`/home/xh/itc_project/sherpa-onnx-2025-1217/build-rknn/install`
  （构建方式见该仓库 `build-rknn-docker.sh`）
- RKNN 运行库与头文件：`/home/xh/itc_project/RK_model_zoo/rknn2/eres2netv2/cpp/3rdparty/rknn`
- 转换环境：`conda activate rknn232`（rknn-toolkit2 2.3.2）
- 交叉编译：docker `sophon-cross-build:latest`（Ubuntu 20.04 / GCC 9.4 / glibc 2.31）

## 准备模型与音频

```sh
sh tools/prepare_models.sh                 # ONNX + 负样本 WAV
python tools/convert_kws_rknn.py --platform rk3588
python tools/convert_kws_rknn.py --platform rk3576
FFMPEG=/path/to/ffmpeg sh tools/gen_wake_wavs.sh   # 16 条 TTS（需联网）
```

## 构建与上板

```sh
sh build.sh rk3588
PLATFORM=rk3588 BOARD_IP=<ip> BOARD_PORT=<port> BOARD_USER=<user> BOARD_PASS=<pass> \
  REMOTE_DIR=rk_kws_demo sh deploy.sh
```

`deploy.sh` 会自动打包 `build/<platform>/bundle`，用 tar 管道上传（板卡不需要
scp 子系统），然后运行 `demo.sh both`。

## 板端实测（2026-11-10，RK3588）

| 模式 | 唤醒 | 误触发 | 加载 | RTF | decode 平均/最大 |
|---|---|---|---|---|---|
| CPU（2 线程） | 16/16 | 0/8 | 1.42–1.50 s | 0.035–0.039 | 12.3–13.3 / 15.5 ms |
| RKNN | 16/16 | 0/8 | 61–64 ms | 0.187–0.216 | 66–77 / 87 ms |

- 板卡：172.16.40.116（Firefly RK3588，Ubuntu 22.04，8 核，glibc 2.35，
  RKNPU 驱动 0.8.2）；包内 `librknnrt.so` 2.3.2 实测可初始化/运行。
- 58.55 / 25.116 当时 SSH 不通，未做第二块板复核。
- 小模型上 CPU 比 NPU 快约 5 倍；RKNN 模式保留用于 NPU 链路演示。
- 测试板未接麦克风：`arecord` 能开、录到静音；`mic_demo.sh` 链路已打通。

## 输入增益测试（2026-11-17，仅测试，未重打交付包）

同事真实录音（45.8 s，约 34 次“小慧”，语音 RMS 约 -54 dBFS）用两遍关键词
`小慧小慧` 在 RK3588 上复跑：

| 增益 | 检出次数 |
|---|---|
| 0 dB（原样） | 5 |
| +10 dB | 14 |
| +20 dB | **16** |
| +30 dB | 16 |
| +20 dB（RKNN） | 16 |

- 同一段音频 TTS 两遍 12/12、单遍 0/12、负样本 0/8（+20 dB，CPU）。
- 3.3 s 处 -4 dBFS 的敲击声在所有配置下都未误触发。
- AGC 离线对比与固定增益的召回上限相同（16–17），所以先加固定增益。
- 用法：`kws_demo --gain-db 20 ...`；麦克风测试：
  `GAIN_DB=20 KEYWORDS=keywords_xiaohui2.txt sh mic_demo.sh`。
- 剩余漏检主要来自“只说了单遍”或两遍间隔不稳；两遍关键词本身要求连续
  token 序列，增益只能解决电平问题。

## 交付打包

```sh
sh build.sh rk3588 && sh packaging/make_delivery.sh rk3588
sh build.sh rk3576 && sh packaging/make_delivery.sh rk3576
```

产物在 `delivery/`（gitignored），每个包自带 README、bin、lib、include、模型、
音频、脚本、SDK 示例与 `SHA256SUMS`。
