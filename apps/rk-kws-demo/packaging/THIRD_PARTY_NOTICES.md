# 第三方组件声明

本交付包包含以下第三方组件，使用时请遵守各自许可：

| 组件 | 许可 | 来源 |
|---|---|---|
| sherpa-onnx（C API / 运行库） | Apache License 2.0 | https://github.com/k2-fsa/sherpa-onnx |
| ONNX Runtime（`libonnxruntime.so`） | MIT License | https://github.com/microsoft/onnxruntime |
| RKNN Runtime（`librknnrt.so`） | Rockchip 许可 | 随 Rockchip RKNPU SDK 分发；再分发/商用请遵循 Rockchip 授权条款 |
| 小慧唤醒模型 | 以原发布页为准 | ModelScope `pkufool/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01` |
| 验收音频（`wavs/wake/`） | 仅用于功能验收 | Microsoft edge-tts 合成（TTS），非真人录音 |

`sdk_example/kws_c_api_example.c` 与 `bin/kws_demo` 为本项目代码，供集成参考。
