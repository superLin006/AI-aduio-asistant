# 本地模型资产（不入库）

本目录由 `tools/prepare_models.sh` 下载、`tools/convert_kws_rknn.py` 转换生成。
仓库不提交 ONNX/RKNN 二进制。

## CPU / ONNX

```text
models/onnx/encoder.int8.onnx   4.8 MB
models/onnx/decoder.onnx        660 KB
models/onnx/joiner.int8.onnx     64 KB
models/onnx/tokens.txt          1.6 KB
```

来源：ModelScope `pkufool/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01`
（`encoder/decoder/joiner-epoch-12-avg-2-chunk-16-left-64`）。

## RKNN 转换源

```text
models/onnx_fp32/encoder.onnx   12 MB
models/onnx_fp32/decoder.onnx  660 KB
models/onnx_fp32/joiner.onnx   248 KB
```

## 板端 RKNN

```text
models/rknn/rk3588/{encoder,decoder,joiner}.rknn   (13.7 MB 合计，fp16)
models/rknn/rk3576/{encoder,decoder,joiner}.rknn   (13.7 MB 合计，fp16)
```

转换环境：`conda activate rknn232`（rknn-toolkit2 2.3.2），
`python tools/convert_kws_rknn.py --platform rk3588`（或 `rk3576`）。

注意：encoder 的 `custom_string` 必须保留 `T=45`、`decode_chunk_len=32` 等 sherpa
元数据；decoder 输入必须是 int64。转换后务必上板跑一次 `demo.sh` 验证。
