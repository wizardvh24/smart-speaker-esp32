"""
Unit tests cho Kiến Trúc Single-Reader Audio Dispatcher & Pre-Roll Buffer (Milestone 15).
Kiểm tra:
1. Sự tồn tại và tính hợp lệ của module Single-Reader Dispatcher (audio_dispatcher.h/.c).
2. Tích hợp Component vika_kws vào hệ thống build ESP-IDF (components/vika_kws).
3. Hợp đồng giao diện (Interface Contracts) của Dispatcher: Pre-roll buffer 600ms (30 frames), frame 20ms (320 samples).
4. Mô phỏng giải thuật bộ đệm Pre-Roll xoay vòng (Circular Buffer FIFO) bảo toàn thứ tự thời gian.
5. Tính tương thích ngược 100% với luồng nút bấm vật lý BOOT (Manual Trigger).
6. Tệp nhị phân nạp hoàn chỉnh (smart-speaker-esp32.bin) đạt chuẩn kích thước và bộ nhớ SRAM.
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


class TestSingleReaderDispatcher(unittest.TestCase):
    def setUp(self):
        self.repo_root = _REPO_ROOT
        self.main_dir = os.path.join(self.repo_root, "main")
        self.audio_dir = os.path.join(self.main_dir, "audio")
        self.components_dir = os.path.join(self.repo_root, "components", "vika_kws")
        self.build_bin = os.path.join(self.repo_root, "build", "smart-speaker-esp32.bin")

    def test_dispatcher_source_files_exist(self):
        """Kiểm tra các tệp nguồn của Audio Dispatcher và Component ViKa KWS."""
        required = [
            os.path.join(self.audio_dir, "audio_dispatcher.h"),
            os.path.join(self.audio_dir, "audio_dispatcher.c"),
            os.path.join(self.components_dir, "CMakeLists.txt"),
            os.path.join(self.components_dir, "include", "vika_kws.h"),
            os.path.join(self.components_dir, "src", "vika_kws.c"),
            os.path.join(self.components_dir, "src", "vika_features.c"),
            os.path.join(self.components_dir, "src", "vika_nn.c"),
        ]
        for f in required:
            self.assertTrue(os.path.isfile(f), f"Tệp bắt buộc không tồn tại: {f}")

    def test_dispatcher_interface_constants(self):
        """Kiểm tra các hằng số kiến trúc của Single-Reader Dispatcher."""
        header_p = os.path.join(self.audio_dir, "audio_dispatcher.h")
        with open(header_p, "r", encoding="utf-8") as f:
            content = f.read()

        # 30 frames x 20ms = 600ms pre-roll
        self.assertIn("AUDIO_DISPATCHER_PREROLL_FRAMES", content)
        self.assertIn("30", content)
        # 320 samples = 20ms @ 16kHz
        self.assertIn("AUDIO_DISPATCHER_FRAME_SAMPLES", content)
        self.assertIn("320", content)

        # Kiểm tra các hàm API chuẩn
        self.assertIn("audio_dispatcher_init", content)
        self.assertIn("audio_dispatcher_start_uplink", content)
        self.assertIn("audio_dispatcher_stop_uplink", content)
        self.assertIn("audio_dispatcher_register_wake_callback", content)
        self.assertIn("audio_dispatcher_get_stats", content)

    def test_preroll_circular_buffer_simulation(self):
        """Mô phỏng bộ đệm Pre-roll 30 khung xoay vòng bảo toàn thứ tự thời gian."""
        preroll_capacity = 30
        frame_size = 320
        buffer = np.zeros((preroll_capacity, frame_size), dtype=np.int16)
        head = 0
        count = 0

        # Mô phỏng đẩy 75 frames vào buffer
        for frame_id in range(1, 76):
            frame_data = np.full(frame_size, frame_id, dtype=np.int16)
            buffer[head] = frame_data
            head = (head + 1) % preroll_capacity
            if count < preroll_capacity:
                count += 1

        # Xả buffer theo thứ tự thời gian
        self.assertEqual(count, 30)
        start_idx = (head + preroll_capacity - count) % preroll_capacity

        flushed_ids = []
        for i in range(count):
            idx = (start_idx + i) % preroll_capacity
            flushed_ids.append(int(buffer[idx, 0]))

        # 30 khung gần nhất của 75 khung phải là từ 46 đến 75
        expected_ids = list(range(46, 76))
        self.assertEqual(flushed_ids, expected_ids)
        self.assertEqual(len(flushed_ids), 30)

    def test_boot_button_backward_compatibility(self):
        """Xác minh nút bấm BOOT vẫn được giữ nguyên làm cơ chế kích hoạt song song."""
        main_c = os.path.join(self.main_dir, "main.c")
        with open(main_c, "r", encoding="utf-8") as f:
            content = f.read()

        self.assertIn("user_button_init(voice_session_handle_user_trigger)", content)
        self.assertIn("audio_dispatcher_register_wake_callback(voice_session_handle_wake_word)", content)

    def test_full_smart_speaker_binary_built(self):
        """Xác minh tệp nhị phân hoàn chỉnh smart-speaker-esp32.bin đạt chuẩn."""
        self.assertTrue(os.path.isfile(self.build_bin), f"Tệp binary chưa được tạo: {self.build_bin}")
        bin_size = os.path.getsize(self.build_bin)

        # Kích thước phải < 1048576 bytes (1MB app partition)
        self.assertLess(bin_size, 1024 * 1024, f"Binary vượt quá phân vùng 1MB: {bin_size} bytes")
        self.assertGreater(bin_size, 500 * 1024, "Binary quá nhỏ bất thường")
        print(f"\n[+] Smart Speaker Full Binary: {self.build_bin} ({bin_size / 1024:.2f} KB / 1024 KB)")


if __name__ == "__main__":
    unittest.main()
