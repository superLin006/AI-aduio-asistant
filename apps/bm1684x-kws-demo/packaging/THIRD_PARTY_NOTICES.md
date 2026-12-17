# 第三方组件声明

本交付包包含以下第三方组件，使用时请遵守各自许可：

| 组件 | 许可 | 来源 |
|---|---|---|
| sherpa-onnx（C/CXX API 与运行库） | Apache License 2.0 | https://github.com/k2-fsa/sherpa-onnx |
| ONNX Runtime（`libonnxruntime.so`） | MIT License | https://github.com/microsoft/onnxruntime |
| 小慧唤醒模型（KWS Zipformer） | 以原发布页为准 | ModelScope `pkufool/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01` |
| 验收音频（`wavs/keywords/`、`wavs/negative/`） | 仅用于功能验收 | 关键词音频为 Microsoft edge-tts 合成（TTS），负样本来自模型发布页 test_wavs 与静音 |

`include/keyword_detector.h`、`lib/libbmkws.so`、`bin/keyword_demo` 与 `sdk_example/` 为本项目代码，供集成参考。
