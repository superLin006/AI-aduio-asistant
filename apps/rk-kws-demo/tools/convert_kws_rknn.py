#!/usr/bin/env python3
"""把小慧 KWS 的 encoder/decoder/joiner 转成 RKNN。

环境: conda activate rknn232 (rknn-toolkit2 2.3.2)
用法:
  python tools/convert_kws_rknn.py --platform rk3588
  python tools/convert_kws_rknn.py --platform rk3576

输入 models/onnx_fp32/{encoder,decoder,joiner}.onnx，输出
models/rknn/<platform>/{encoder,decoder,joiner}.rknn（fp16，不量化）。
"""
import argparse
import os
import time

import onnx
from rknn.api import RKNN

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def convert(name, model, inputs, sizes, custom, out):
    print("=" * 24, name, flush=True)
    rknn = RKNN(verbose=False)
    try:
        ret = rknn.config(target_platform=PLATFORM, optimization_level=3, custom_string=custom)
        if ret:
            raise RuntimeError(f"config failed: {ret}")
        ret = rknn.load_onnx(model=model, inputs=inputs, input_size_list=sizes)
        if ret:
            raise RuntimeError(f"load_onnx failed: {ret}")
        t0 = time.time()
        ret = rknn.build(do_quantization=False)
        print(f"build ret={ret} {time.time() - t0:.1f}s", flush=True)
        if ret:
            raise RuntimeError(f"build failed: {ret}")
        ret = rknn.export_rknn(out)
        if ret:
            raise RuntimeError(f"export failed: {ret}")
        print(f"OK {out} {os.path.getsize(out)} bytes", flush=True)
    finally:
        rknn.release()


def main():
    global PLATFORM
    ap = argparse.ArgumentParser()
    ap.add_argument("--platform", required=True, choices=("rk3588", "rk3576"))
    ap.add_argument("--onnx-dir", default=os.path.join(ROOT, "models", "onnx_fp32"))
    ap.add_argument("--out-dir", default=None)
    args = ap.parse_args()
    PLATFORM = args.platform
    out_dir = args.out_dir or os.path.join(ROOT, "models", "rknn", PLATFORM)
    os.makedirs(out_dir, exist_ok=True)

    enc = os.path.join(args.onnx_dir, "encoder.onnx")
    dec = os.path.join(args.onnx_dir, "decoder.onnx")
    joi = os.path.join(args.onnx_dir, "joiner.onnx")
    for p in (enc, dec, joi):
        if not os.path.isfile(p):
            raise SystemExit(f"缺少 {p}（先运行 tools/prepare_models.sh）")

    m = onnx.load(enc, load_external_data=False)
    meta = [(p.key, p.value) for p in m.metadata_props]
    custom = ";".join(f"{k}={v}" for k, v in meta if ";" not in v and "=" not in v)
    if len(custom.encode()) >= 1024:
        raise SystemExit("encoder metadata 超过 RKNN custom_string 上限")
    names, sizes = [], []
    for v in m.graph.input:
        names.append(v.name)
        sizes.append([d.dim_value if d.dim_value else 1 for d in v.type.tensor_type.shape.dim])

    convert("joiner", joi, ["encoder_out", "decoder_out"], [[1, 320], [1, 320]],
            "joiner_dim=320", os.path.join(out_dir, "joiner.rknn"))
    convert("decoder", dec, ["y"], [[1, 2]], "context_size=2;vocab_size=197",
            os.path.join(out_dir, "decoder.rknn"))
    convert("encoder", enc, names, sizes, custom, os.path.join(out_dir, "encoder.rknn"))

    print("注意: decoder 输入必须是 int64；上板后用 rknn_probe 或直接跑 demo 验证。")
    print("CONVERSION_DONE", out_dir)


if __name__ == "__main__":
    main()
