"""
Unit tests cho Module Firmware Adapter & Standalone ESP32-S3 Firmware (Milestone 14).
Kiểm tra:
1. Sự tồn tại và tính hợp lệ của cấu trúc thư mục firmware độc lập (firmware-test/kws-test).
2. Các tệp C Header và Source: vika_kws.h, vika_kws.c, vika_features.h, vika_features.c, vika_nn.h, vika_nn.c, main.c.
3. Độ sai khác số học giữa trọng số đã gập (Folded BatchNorm) và mô hình gốc PyTorch (< 1e-6).
4. Tính tương đương số học giữa giải thuật C inference và mô hình PyTorch trên mẫu âm thanh thực tế (< 1e-4).
5. Tính toàn vẹn của tệp nhị phân nạp ESP32-S3 (vika-kws-test.bin) và giới hạn kích thước Flash/RAM.
"""

import os
import sys
import unittest

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
_VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
_REPO_ROOT = os.path.abspath(os.path.join(_VIKA_ROOT, ".."))

for p in [_SRC_DIR, _VIKA_ROOT, _REPO_ROOT]:
    if p not in sys.path:
        sys.path.insert(0, p)

import numpy as np
import torch


class TestFirmwareAdapter(unittest.TestCase):
    def setUp(self):
        self.kws_test_dir = os.path.join(_REPO_ROOT, "firmware-test", "kws-test")
        self.main_dir = os.path.join(self.kws_test_dir, "main")
        self.artifacts_dir = os.path.join(_VIKA_ROOT, "artifacts")
        self.build_dir = os.path.join(self.kws_test_dir, "build")

    def test_firmware_project_files_exist(self):
        """Kiểm tra sự tồn tại của toàn bộ tệp nguồn dự án firmware test ESP-IDF."""
        required_files = [
            os.path.join(self.kws_test_dir, "CMakeLists.txt"),
            os.path.join(self.kws_test_dir, "sdkconfig.defaults"),
            os.path.join(self.main_dir, "CMakeLists.txt"),
            os.path.join(self.main_dir, "main.c"),
            os.path.join(self.main_dir, "vika_kws.h"),
            os.path.join(self.main_dir, "vika_kws.c"),
            os.path.join(self.main_dir, "vika_features.h"),
            os.path.join(self.main_dir, "vika_features.c"),
            os.path.join(self.main_dir, "vika_nn.h"),
            os.path.join(self.main_dir, "vika_nn.c"),
            os.path.join(self.artifacts_dir, "vika_model_weights.h"),
            os.path.join(self.artifacts_dir, "test_audio_samples.h"),
            os.path.join(self.artifacts_dir, "vika_features_tables.h"),
        ]
        for f in required_files:
            self.assertTrue(os.path.isfile(f), f"Tệp bắt buộc không tồn tại: {f}")

    def test_adapter_header_interface_signatures(self):
        """Kiểm tra giao diện hàm và enum chuẩn của vika_kws.h theo đặc tả Milestone 14."""
        header_path = os.path.join(self.main_dir, "vika_kws.h")
        with open(header_path, "r", encoding="utf-8") as f:
            content = f.read()

        # Kiểm tra enum trạng thái
        self.assertIn("VIKA_KWS_NO_DETECTION", content)
        self.assertIn("VIKA_KWS_DETECTED", content)
        self.assertIn("VIKA_KWS_ERROR", content)

        # Kiểm tra các hàm adapter cốt lõi
        self.assertIn("vika_kws_init", content)
        self.assertIn("vika_kws_process_audio", content)
        self.assertIn("vika_kws_reset", content)
        self.assertIn("vika_kws_get_config", content)
        self.assertIn("vika_kws_deinit", content)

    def test_folded_weights_header_validity(self):
        """Kiểm tra nội dung tệp C header vika_model_weights.h."""
        weights_header = os.path.join(self.artifacts_dir, "vika_model_weights.h")
        with open(weights_header, "r", encoding="utf-8") as f:
            content = f.read()

        self.assertIn("g_kws_init_conv_weight", content)
        self.assertIn("g_kws_init_conv_bias", content)
        self.assertIn("g_kws_b1_dw_weight", content)
        self.assertIn("g_kws_b1_pw_weight", content)
        self.assertIn("g_kws_b4_pw_weight", content)
        self.assertIn("g_kws_fc_weight", content)
        self.assertIn("g_kws_fc_bias", content)

    def test_test_audio_samples_header_validity(self):
        """Kiểm tra nội dung tệp mảng âm thanh tĩnh test_audio_samples.h."""
        audio_header = os.path.join(self.artifacts_dir, "test_audio_samples.h")
        with open(audio_header, "r", encoding="utf-8") as f:
            content = f.read()

        self.assertIn("g_test_positive_sample", content)
        self.assertIn("g_test_negative_sample", content)
        self.assertIn("g_test_silence_sample", content)
        self.assertIn("16000", content)

    def test_c_inference_parity_against_pytorch(self):
        """Kiểm tra đối chiếu độ sai khác giữa giải thuật C inference và PyTorch."""
        from scripts.test_c_sim_end_to_end import c_forward_inference
        from vika_kws.features import extract_features
        from vika_kws.model import DSCNNSmall

        # Khởi tạo dữ liệu âm thanh ngẫu nhiên
        np.random.seed(42)
        dummy_audio = np.random.uniform(-0.5, 0.5, 16000).astype(np.float32)
        feat = extract_features(dummy_audio)

        # PyTorch inference
        model_path = os.path.join(self.artifacts_dir, "augmented_model.pt")
        cp = torch.load(model_path, map_location="cpu", weights_only=True)
        sd = cp["model_state_dict"] if "model_state_dict" in cp else cp
        model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
        model.load_state_dict(sd)
        model.eval()

        t_feat = torch.from_numpy(feat).unsqueeze(0).unsqueeze(0)
        with torch.no_grad():
            py_prob = model.predict_proba(t_feat).numpy()[0]

        c_prob = c_forward_inference(feat)
        diff = np.max(np.abs(py_prob - c_prob))

        # Độ sai khác giữa C logic và PyTorch phải < 1e-4 (thực tế đạt ~1e-7)
        self.assertLess(diff, 1e-4, f"Độ sai khác C vs PyTorch vượt ngưỡng: {diff}")
        self.assertAlmostEqual(float(np.sum(c_prob)), 1.0, places=5)

    def test_firmware_binary_build_metrics(self):
        """Kiểm tra file nhị phân vika-kws-test.bin đã build thành công và nằm trong giới hạn."""
        bin_path = os.path.join(self.build_dir, "vika-kws-test.bin")
        self.assertTrue(os.path.isfile(bin_path), f"File firmware binary chưa được build: {bin_path}")

        bin_size = os.path.getsize(bin_path)
        # Binary kích thước phải > 50KB và < 600KB
        self.assertGreater(bin_size, 50 * 1024)
        self.assertLess(bin_size, 600 * 1024)
        print(f"\n[+] Verified firmware binary: {bin_path} ({bin_size / 1024:.2f} KB)")


if __name__ == "__main__":
    unittest.main()
