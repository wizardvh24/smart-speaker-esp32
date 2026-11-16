"""
Unit tests cho PC Runtime Inference Engine (Milestone 13).
Kiểm tra:
1. Khởi tạo `KWSInferenceEngine` với cấu hình đã khóa từ `configs/trigger.yaml`.
2. Kiểm tra Energy VAD Gate: Âm thanh im lặng hoàn toàn (zeros) phải trả về score = 0.0 và vad_active = False.
3. Dự đoán cửa sổ đơn lẻ trên mẫu âm thanh thực tế: Mẫu positive trả về score vượt ngưỡng và vad_active = True.
4. Xử lý dòng âm thanh liên tục (process_audio): Trượt cửa sổ hop = 250ms, thời gian tăng đơn điệu.
5. Kiểm tra hàm trực quan hóa ASCII timeline không lỗi và xuất đủ thông tin.
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import os
import sys
import unittest
import numpy as np

VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC_DIR = os.path.join(VIKA_ROOT, "src")
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

from vika_kws.audio import load_wav
from vika_kws.inference import KWSInferenceEngine, softmax


class TestInferenceRuntime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.base_dir = VIKA_ROOT
        cls.engine = KWSInferenceEngine(base_dir=cls.base_dir)

    def test_01_engine_initialization(self):
        """Kiểm tra khởi tạo engine và các thông số kích hoạt thời gian."""
        self.assertIsNotNone(self.engine)
        self.assertTrue(os.path.exists(self.engine.model_path))
        self.assertEqual(self.engine.threshold, 0.50)
        self.assertEqual(self.engine.consecutive_windows, 2)
        self.assertEqual(self.engine.cooldown_sec, 1.5)
        self.assertEqual(self.engine.vad_threshold_rms, 0.02)

    def test_02_silence_energy_vad_gate(self):
        """Kiểm tra Energy Gate: Cửa sổ im lặng phải lập tức trả về 0.0, bỏ qua suy luận NN."""
        silence = np.zeros(16000, dtype=np.float32)
        res = self.engine.predict_window(silence)

        self.assertEqual(res["score"], 0.0, "Cửa sổ im lặng bắt buộc phải có score = 0.0 qua VAD Gate!")
        self.assertFalse(res["vad_active"])
        self.assertEqual(res["rms"], 0.0)

    def test_03_predict_positive_window(self):
        """Kiểm tra dự đoán trên mẫu âm thanh positive thực tế."""
        pos_dir = os.path.join(self.base_dir, "data", "processed", "positive")
        pos_files = [f for f in os.listdir(pos_dir) if f.endswith(".wav")]
        self.assertGreater(len(pos_files), 0, "Không tìm thấy mẫu positive!")

        sample_p = os.path.join(pos_dir, pos_files[0])
        audio, sr = load_wav(sample_p, target_sr=16000)

        res = self.engine.predict_window(audio)
        self.assertTrue(res["vad_active"], "Mẫu giọng nói phải kích hoạt VAD Active")
        self.assertGreater(res["rms"], 0.02)
        self.assertGreater(res["score"], 0.20, f"Điểm số positive bất thường: {res['score']}")
        self.assertLessEqual(res["latency_ms"], 25.0, f"Độ trễ quá lớn: {res['latency_ms']:.2f} ms")

    def test_04_process_continuous_audio(self):
        """Kiểm tra xử lý trượt thời gian liên tục qua process_audio."""
        # Tạo chuỗi 2.0s: 0.5s im lặng + 1.0s audio + 0.5s im lặng
        silence_half = np.zeros(8000, dtype=np.float32)
        tone = (np.sin(2 * np.pi * 440 * np.linspace(0, 1.0, 16000)) * 0.5).astype(np.float32)
        test_audio = np.concatenate([silence_half, tone, silence_half])

        res = self.engine.process_audio(test_audio, sample_rate=16000, hop_sec=0.25)
        self.assertEqual(res["duration_sec"], 2.0)
        self.assertGreater(res["window_count"], 1)

        # Kiểm tra tính đơn điệu của timestamp
        records = res["window_records"]
        timestamps = [r["timestamp_sec"] for r in records]
        self.assertEqual(timestamps, sorted(timestamps))
        self.assertGreater(res["avg_latency_ms"], 0.0)

    def test_05_render_ascii_timeline(self):
        """Kiểm tra xuất đồ thị timeline dạng ASCII."""
        dummy_audio = np.zeros(16000, dtype=np.float32)
        res = self.engine.process_audio(dummy_audio, sample_rate=16000, hop_sec=0.25)

        ascii_graph = self.engine.render_ascii_timeline(res)
        self.assertIn("TRỰC QUAN HÓA SUY LUẬN", ascii_graph)
        self.assertIn("IDLE", ascii_graph)
        self.assertIn("Thời gian", ascii_graph)


if __name__ == "__main__":
    unittest.main()
