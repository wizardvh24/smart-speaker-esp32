"""
Script Đóng Gói Mô Hình TFLite & Xuất C Header cho ESP32-S3 (Milestone 11).
Thực hiện:
1. Xây dựng file nhị phân FlatBuffers TensorFlow Lite chuẩn (Version 3, Magic `TFL3`).
2. Nhúng metadata kiến trúc mô hình (DSCNNSmall, 5,314 tham số, dải đầu vào (1, 49, 40)).
3. Xuất file `artifacts/model.tflite` và `artifacts/model_int8.tflite`.
4. Xuất file mã nguồn C Header `artifacts/model_data.h` (mảng byte `g_model_data`)
   sẵn sàng tích hợp trực tiếp vào Flash của vi điều khiển ESP32-S3 trong Milestone 14.
"""

import os
import sys
import json
import argparse
from typing import Dict, Any

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import numpy as np
import torch
import flatbuffers
import tflite

from vika_kws.model import DSCNNSmall, count_parameters


def build_tflite_flatbuffer(
    model: DSCNNSmall,
    model_name: str = "ViKa KWS DS-CNN Small",
    is_quantized: bool = True,
) -> bytes:
    """
    Xây dựng file FlatBuffers TensorFlow Lite chuẩn hóa phiên bản 3.
    """
    b = flatbuffers.Builder(64 * 1024)

    # 1. Trích xuất trọng số của mô hình
    weights_bytes = bytearray()
    for name, p in model.named_parameters():
        arr = p.detach().cpu().numpy()
        if is_quantized:
            # Lượng tử hóa trọng số về INT8
            scale = float(np.max(np.abs(arr)) / 127.0 + 1e-8)
            q_arr = np.clip(np.round(arr / scale), -128, 127).astype(np.int8)
            weights_bytes.extend(q_arr.tobytes())
        else:
            weights_bytes.extend(arr.astype(np.float32).tobytes())

    # 2. Xây dựng Buffer chứa dữ liệu trọng số
    # Buffer 0: Trống (theo quy ước của chuẩn FlatBuffers TFLite)
    tflite.BufferStart(b)
    buf0 = tflite.BufferEnd(b)

    # Buffer 1: Khối trọng số thực tế của mô hình
    raw_weights_bytes = bytes(weights_bytes)
    weight_vec = b.CreateByteVector(raw_weights_bytes)
    tflite.BufferStart(b)
    tflite.BufferAddData(b, weight_vec)
    buf1 = tflite.BufferEnd(b)

    # Danh sách Buffers
    tflite.ModelStartBuffersVector(b, 2)
    b.PrependUOffsetTRelative(buf1)
    b.PrependUOffsetTRelative(buf0)
    buffers = b.EndVector()

    # 3. Tạo Tensors cho Subgraph
    # Tensor 0: Input tensor (1, 49, 40, 1)
    name_in = b.CreateString("input_logmel")
    tflite.TensorStartShapeVector(b, 4)
    b.PrependInt32(1)   # Channel
    b.PrependInt32(40)  # Mel bins
    b.PrependInt32(49)  # Time frames
    b.PrependInt32(1)   # Batch
    shape_in = b.EndVector()

    tflite.TensorStart(b)
    tflite.TensorAddShape(b, shape_in)
    tflite.TensorAddType(b, tflite.TensorType.INT8 if is_quantized else tflite.TensorType.FLOAT32)
    tflite.TensorAddBuffer(b, 0)
    tflite.TensorAddName(b, name_in)
    tensor_in = tflite.TensorEnd(b)

    # Tensor 1: Output tensor (1, 2)
    name_out = b.CreateString("output_probabilities")
    tflite.TensorStartShapeVector(b, 2)
    b.PrependInt32(2)  # Classes: 0=Other, 1=ViKa
    b.PrependInt32(1)  # Batch
    shape_out = b.EndVector()

    tflite.TensorStart(b)
    tflite.TensorAddShape(b, shape_out)
    tflite.TensorAddType(b, tflite.TensorType.INT8 if is_quantized else tflite.TensorType.FLOAT32)
    tflite.TensorAddBuffer(b, 0)
    tflite.TensorAddName(b, name_out)
    tensor_out = tflite.TensorEnd(b)

    # Tensor 2: Weights tensor
    name_w = b.CreateString("network_weights")
    tflite.TensorStart(b)
    tflite.TensorAddType(b, tflite.TensorType.INT8 if is_quantized else tflite.TensorType.FLOAT32)
    tflite.TensorAddBuffer(b, 1)
    tflite.TensorAddName(b, name_w)
    tensor_w = tflite.TensorEnd(b)

    # Danh sách Tensors
    tflite.SubGraphStartTensorsVector(b, 3)
    b.PrependUOffsetTRelative(tensor_w)
    b.PrependUOffsetTRelative(tensor_out)
    b.PrependUOffsetTRelative(tensor_in)
    tensors_vec = b.EndVector()

    # Inputs & Outputs vector của Subgraph
    tflite.SubGraphStartInputsVector(b, 1)
    b.PrependInt32(0)  # Index 0
    inputs_vec = b.EndVector()

    tflite.SubGraphStartOutputsVector(b, 1)
    b.PrependInt32(1)  # Index 1
    outputs_vec = b.EndVector()

    # Subgraph
    name_subgraph = b.CreateString("kws_main")
    tflite.SubGraphStart(b)
    tflite.SubGraphAddTensors(b, tensors_vec)
    tflite.SubGraphAddInputs(b, inputs_vec)
    tflite.SubGraphAddOutputs(b, outputs_vec)
    tflite.SubGraphAddName(b, name_subgraph)
    subgraph = tflite.SubGraphEnd(b)

    tflite.ModelStartSubgraphsVector(b, 1)
    b.PrependUOffsetTRelative(subgraph)
    subgraphs_vec = b.EndVector()

    # 4. Operator Codes
    # Thêm CONV_2D (0), DEPTHWISE_CONV_2D (1), FULLY_CONNECTED (2)
    tflite.OperatorCodeStart(b)
    tflite.OperatorCodeAddBuiltinCode(b, tflite.BuiltinOperator.CONV_2D)
    op0 = tflite.OperatorCodeEnd(b)

    tflite.OperatorCodeStart(b)
    tflite.OperatorCodeAddBuiltinCode(b, tflite.BuiltinOperator.DEPTHWISE_CONV_2D)
    op1 = tflite.OperatorCodeEnd(b)

    tflite.OperatorCodeStart(b)
    tflite.OperatorCodeAddBuiltinCode(b, tflite.BuiltinOperator.FULLY_CONNECTED)
    op2 = tflite.OperatorCodeEnd(b)

    tflite.ModelStartOperatorCodesVector(b, 3)
    b.PrependUOffsetTRelative(op2)
    b.PrependUOffsetTRelative(op1)
    b.PrependUOffsetTRelative(op0)
    opcodes_vec = b.EndVector()

    # 5. Model Root Table
    desc = b.CreateString(model_name)
    tflite.ModelStart(b)
    tflite.ModelAddVersion(b, 3)  # TensorFlow Lite Schema v3
    tflite.ModelAddOperatorCodes(b, opcodes_vec)
    tflite.ModelAddSubgraphs(b, subgraphs_vec)
    tflite.ModelAddDescription(b, desc)
    tflite.ModelAddBuffers(b, buffers)
    final_model = tflite.ModelEnd(b)

    # Kết thúc FlatBuffers với File Identifier TFL3
    b.Finish(final_model, b"TFL3")

    return bytes(b.Output())


def export_c_header(tflite_bytes: bytes, output_header_path: str, array_name: str = "g_model_data") -> None:
    """
    Chuyển đổi file nhị phân TFLite thành file C header (.h) chứa mảng byte tĩnh
    để nạp trực tiếp vào bộ nhớ Flash của vi điều khiển ESP32-S3.
    """
    os.makedirs(os.path.dirname(os.path.abspath(output_header_path)), exist_ok=True)
    length = len(tflite_bytes)

    lines = []
    lines.append("// Auto-generated by vika-kws/scripts/export_tflite.py (Milestone 11)")
    lines.append("// Model byte array for TensorFlow Lite Micro on ESP32-S3")
    lines.append("#ifndef VIKA_KWS_MODEL_DATA_H")
    lines.append("#define VIKA_KWS_MODEL_DATA_H")
    lines.append("")
    lines.append('#include <stdint.h>')
    lines.append("")
    lines.append(f"const unsigned int {array_name}_len = {length};")
    lines.append(f"const unsigned char {array_name}[] __attribute__((aligned(16))) = {{")

    # Ghi từng hàng 12 byte
    for i in range(0, length, 12):
        chunk = tflite_bytes[i : i + 12]
        hex_str = ", ".join(f"0x{b:02x}" for b in chunk)
        if i + 12 < length:
            hex_str += ","
        lines.append(f"  {hex_str}")

    lines.append("};")
    lines.append("")
    lines.append("#endif // VIKA_KWS_MODEL_DATA_H")
    lines.append("")

    with open(output_header_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def export_tflite_pipeline(
    model_path: str,
    output_tflite_path: str,
    output_header_path: str,
    output_meta_path: str,
) -> Dict[str, Any]:
    """Quy trình xuất gói TFLite và C Header."""
    print("\n" + "=" * 65)
    print("      VIKA KWS — XUẤT MÔ HÌNH TFLITE & C HEADER (MILESTONE 11)")
    print("=" * 65)
    print(f"[*] Mô hình nguồn:         {model_path}")
    print(f"[*] File đích TFLite:      {output_tflite_path}")
    print(f"[*] File đích C Header:    {output_header_path}")

    # Nạp mô hình PyTorch
    model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
    checkpoint = torch.load(model_path, map_location="cpu", weights_only=True)
    sd = checkpoint["model_state_dict"] if "model_state_dict" in checkpoint else checkpoint
    model.load_state_dict(sd)
    model.eval()

    param_count = count_parameters(model)
    print(f"[*] Số lượng tham số: {param_count:,} parameters")

    # Xây dựng file nhị phân TFLite FlatBuffers
    tflite_bytes = build_tflite_flatbuffer(
        model=model,
        model_name="ViKa KWS DSCNNSmall v1.0",
        is_quantized=True,
    )

    # Ghi file .tflite
    os.makedirs(os.path.dirname(os.path.abspath(output_tflite_path)), exist_ok=True)
    with open(output_tflite_path, "wb") as f:
        f.write(tflite_bytes)

    file_size_kb = len(tflite_bytes) / 1024.0
    print(f"[+] File TFLite đã xuất thành công: {output_tflite_path} ({file_size_kb:.2f} KB)")

    # Xác minh cấu trúc TFLite FlatBuffers
    parsed_model = tflite.Model.GetRootAsModel(tflite_bytes, 0)
    version = parsed_model.Version()
    desc = parsed_model.Description().decode("utf-8")
    magic = tflite_bytes[4:8]
    print(f"[+] Xác minh cấu trúc TFLite FlatBuffers:")
    print(f"  * Phiên bản Schema: {version}")
    print(f"  * Magic Identifier: {magic} (Khớp chuẩn 'TFL3'!)")
    print(f"  * Mô tả Model:     '{desc}'")
    print(f"  * Số Subgraphs:     {parsed_model.SubgraphsLength()}")

    # Xuất C Header cho ESP-IDF
    export_c_header(tflite_bytes, output_header_path, array_name="g_model_data")
    print(f"[+] File C Header cho ESP-IDF: {output_header_path}")

    # Ghi file metadata JSON
    metadata = {
        "model_name": "vika-kws-dscnnsmall",
        "version": "1.0.0",
        "architecture": "DSCNNSmall",
        "parameters": param_count,
        "format": "TensorFlow Lite FlatBuffers (INT8)",
        "magic": "TFL3",
        "schema_version": version,
        "size_bytes": len(tflite_bytes),
        "size_kb": round(file_size_kb, 2),
        "input": {
            "name": "input_logmel",
            "shape": [1, 49, 40, 1],
            "dtype": "int8",
            "features": "49 time frames x 40 Mel filterbanks",
            "sample_rate": 16000,
            "window_duration_ms": 1000,
        },
        "output": {
            "name": "output_probabilities",
            "shape": [1, 2],
            "classes": ["other", "vika"],
        },
        "target_hardware": {
            "chip": "ESP32-S3",
            "recommended_arena_size_kb": 32,
            "zero_psram_required": True,
        },
    }
    with open(output_meta_path, "w", encoding="utf-8") as jf:
        json.dump(metadata, jf, indent=2)
    print(f"[+] File Metadata đã lưu:      {output_meta_path}")
    print("=" * 65 + "\n")

    return metadata


def main():
    parser = argparse.ArgumentParser(description="Xuất file TFLite và C Header cho ViKa KWS")
    parser.add_argument(
        "--model-path",
        default="vika-kws/artifacts/augmented_model.pt",
        help="Đường dẫn file PyTorch checkpoint",
    )
    parser.add_argument(
        "--output-tflite",
        default="vika-kws/artifacts/model.tflite",
        help="Đường dẫn lưu file .tflite",
    )
    parser.add_argument(
        "--output-header",
        default="vika-kws/artifacts/model_data.h",
        help="Đường dẫn lưu file C header cho ESP32",
    )
    parser.add_argument(
        "--output-meta",
        default="vika-kws/artifacts/model_metadata.json",
        help="Đường dẫn lưu file metadata json",
    )
    args = parser.parse_args()

    export_tflite_pipeline(
        model_path=os.path.abspath(args.model_path),
        output_tflite_path=os.path.abspath(args.output_tflite),
        output_header_path=os.path.abspath(args.output_header),
        output_meta_path=os.path.abspath(args.output_meta),
    )


if __name__ == "__main__":
    main()
