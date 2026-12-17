# 本地模型资产（不入库）

本目录由 `tools/prepare_models.sh` 下载生成，仓库不提交 ONNX 二进制。

```text
models/onnx/encoder.int8.onnx   4.8 MB
models/onnx/decoder.onnx        660 KB
models/onnx/joiner.int8.onnx     64 KB
models/onnx/tokens.txt          1.6 KB
```

来源：ModelScope `pkufool/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01`
（`encoder/decoder/joiner-epoch-12-avg-2-chunk-16-left-64`）。
