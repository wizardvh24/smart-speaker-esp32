"""
Script Xuất Mô Hình KWS sang ONNX (Milestone 11).
Chuyển đổi PyTorch checkpoint (`augmented_model.pt`) sang định dạng ONNX tiêu chuẩn:
- Tensor đầu vào: [1, 1, 49, 40] float32 (Log-Mel Spectrogram).
- Tensor đầu ra: [1, 2] float32 (Logits / Xác suất phân loại 2 lớp).
- Kiểm tra tính hợp lệ bằng onnx.checker và đối chiếu đầu ra với onnxruntime.
"""

import os
import sys
import argparse
import numpy as np

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import torch
import onnx
import onnxruntime as ort

from vika_kws.model import DSCNNSmall, count_parameters


def export_to_onnx(
    model_path: str,
    output_onnx_path: str,
    opset_version: int = 14,
) -> str:
    """Xuất mô hình DSCNNSmall sang file ONNX."""
    print("\n" + "=" * 65)
    print("      VIKA KWS — XUẤT MÔ HÌNH SANG ĐỊNH DẠNG ONNX (MILESTONE 11)")
    print("=" * 65)
    print(f"[*] Mô hình nguồn PyTorch: {model_path}")
    print(f"[*] Đường dẫn đích ONNX:    {output_onnx_path}")

    # Khởi tạo mô hình và nạp trọng số
    model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
    checkpoint = torch.load(model_path, map_location="cpu", weights_only=True)
    sd = checkpoint["model_state_dict"] if "model_state_dict" in checkpoint else checkpoint
    model.load_state_dict(sd)
    model.eval()

    param_count = count_parameters(model)
    print(f"[*] Số lượng tham số: {param_count:,} parameters")

    # Tạo dummy input tương ứng 1 cửa sổ 1.0s (1, 1, 49, 40)
    dummy_input = torch.randn(1, 1, 49, 40, dtype=torch.float32)

    os.makedirs(os.path.dirname(os.path.abspath(output_onnx_path)), exist_ok=True)

    # Xuất ONNX bằng legacy TorchScript engine (bảo đảm tương thích tuyệt đối)
    torch.onnx.export(
        model,
        dummy_input,
        output_onnx_path,
        export_params=True,
        opset_version=opset_version,
        do_constant_folding=True,
        input_names=["input"],
        output_names=["output"],
        dynamic_axes={"input": {0: "batch_size"}, "output": {0: "batch_size"}},
        dynamo=False,
    )

    # 1. Kiểm tra cấu trúc đồ thị ONNX
    onnx_model = onnx.load(output_onnx_path)
    onnx.checker.check_model(onnx_model)
    print("[+] Kiểm tra onnx.checker.check_model: HỢP LỆ 100%!")

    # 2. Đối chiếu suy luận PyTorch vs ONNX Runtime trên dummy input
    with torch.no_grad():
        pt_out = model(dummy_input).numpy()

    ort_session = ort.InferenceSession(output_onnx_path)
    ort_inputs = {ort_session.get_inputs()[0].name: dummy_input.numpy()}
    ort_out = ort_session.run(None, ort_inputs)[0]

    max_diff = float(np.max(np.abs(pt_out - ort_out)))
    print(f"[+] Kiểm tra tính tương đương số học: Max Abs Diff = {max_diff:.2e}")
    if max_diff < 1e-4:
        print("[+] Kết quả PyTorch và ONNX Runtime: KHỚP NHAU TUYỆT ĐỐI!")
    else:
        print("[!] CẢNH BÁO: Phát hiện sai lệch số học vượt ngưỡng 1e-4!")

    file_size_kb = os.path.getsize(output_onnx_path) / 1024
    print(f"[+] Kích thước file ONNX: {file_size_kb:.2f} KB")
    print("=" * 65 + "\n")

    return output_onnx_path


def main():
    parser = argparse.ArgumentParser(description="Xuất mô hình ViKa KWS sang ONNX")
    parser.add_argument(
        "--model-path",
        default="vika-kws/artifacts/augmented_model.pt",
        help="Đường dẫn file mô hình PyTorch",
    )
    parser.add_argument(
        "--output-path",
        default="vika-kws/artifacts/model.onnx",
        help="Đường dẫn xuất file ONNX",
    )
    parser.add_argument(
        "--opset",
        type=int,
        default=14,
        help="Phiên bản ONNX opset (mặc định 14)",
    )
    args = parser.parse_args()

    export_to_onnx(
        model_path=os.path.abspath(args.model_path),
        output_onnx_path=os.path.abspath(args.output_path),
        opset_version=args.opset,
    )


if __name__ == "__main__":
    main()
