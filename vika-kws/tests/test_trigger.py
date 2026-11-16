"""
Unit tests cho Module Xử Lý Dự Đoán Theo Thời Gian & Ngưỡng Kích Hoạt (Milestone 10).
Kiểm tra các trường hợp:
1. Loại bỏ đỉnh nhọn giả mạo (Spike Rejection): 1 đỉnh ngẫu nhiên không gây kích hoạt nhầm.
2. Xác nhận từ khóa hợp lệ (Consecutive Confirmation): 2 cửa sổ liên tiếp vượt ngưỡng kích hoạt 1 lần duy nhất.
3. Thời gian nghỉ Cooldown: không tạo sự kiện kích hoạt kép khi người dùng tiếp tục nói câu dài.
4. Điều kiện Reset: tự động trở về IDLE khi hết cooldown và âm thanh hạ nhiệt.
5. Làm mượt điểm số (Moving Average Smoothing).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import unittest
from vika_kws.trigger import TemporalTrigger, TriggerState, WakeEvent


class TestTemporalTrigger(unittest.TestCase):
    def setUp(self):
        self.trigger = TemporalTrigger(
            threshold=0.65,
            consecutive_windows=2,
            cooldown_sec=1.0,
            reset_threshold=0.35,
            hop_sec=0.25,
            smoothing_window=1,
        )

    def test_spike_rejection(self):
        """Kiểm tra: 1 đỉnh điểm số đơn lẻ (nhiễu ngẫu nhiên) KHÔNG được phép kích hoạt."""
        # Chuỗi: [yên lặng, yên lặng, đỉnh nhiễu, yên lặng, yên lặng]
        scores = [0.10, 0.15, 0.88, 0.12, 0.08]
        events = self.trigger.process_score_sequence(scores)

        self.assertEqual(len(events), 0, "Đỉnh nhọn đơn lẻ không được phép kích hoạt sự kiện wake!")
        self.assertEqual(self.trigger.state, TriggerState.IDLE)

    def test_valid_consecutive_trigger(self):
        """Kiểm tra: 2 cửa sổ liên tiếp vượt ngưỡng phải kích hoạt CHÍNH XÁC 1 LẦN."""
        # Chuỗi: [yên lặng, ViKa bắt đầu, ViKa đạt đỉnh, kết thúc]
        scores = [0.10, 0.72, 0.85, 0.20]
        events = self.trigger.process_score_sequence(scores)

        self.assertEqual(len(events), 1, "Phải kích hoạt đúng 1 lần khi có 2 cửa sổ liên tiếp đạt ngưỡng!")
        ev = events[0]
        self.assertAlmostEqual(ev.score, 0.85)
        self.assertEqual(ev.window_index, 2)
        self.assertEqual(ev.consecutive_count, 2)
        # Sau khi kích hoạt phải chuyển sang COOLDOWN
        self.assertEqual(self.trigger.state, TriggerState.COOLDOWN)

    def test_cooldown_anti_chattering(self):
        """Kiểm tra: không kích hoạt kép (double trigger) khi người dùng nói kéo dài."""
        # Chuỗi: [ViKa 1, ViKa 2 (trigger), tiếp tục nói câu dài với điểm cao...]
        # hop_sec = 0.25s, cooldown = 1.0s -> cần ít nhất 4 cửa sổ để hết cooldown
        scores = [0.70, 0.80, 0.90, 0.85, 0.75, 0.68, 0.20]
        events = self.trigger.process_score_sequence(scores)

        self.assertEqual(len(events), 1, "Chỉ được phép kích hoạt 1 lần duy nhất, không rung lắc liên tiếp!")

    def test_cooldown_recovery_and_second_wake(self):
        """Kiểm tra: sau khi hết cooldown và âm thanh hạ nhiệt, có thể đánh thức lần 2 bình thường."""
        # Lần gọi 1: [0.75, 0.85] -> Trigger tại index 1
        # Nghỉ 4 cửa sổ (1.0s): [0.1, 0.1, 0.1, 0.1] -> Về IDLE
        # Lần gọi 2: [0.78, 0.82] -> Trigger tại index 7
        scores = [
            0.75, 0.85,           # Gọi lần 1 -> Trigger tại index 1
            0.10, 0.10, 0.10, 0.10, # Cooldown kết thúc và hạ nhiệt
            0.78, 0.82,           # Gọi lần 2 -> Trigger tại index 7
        ]
        events = self.trigger.process_score_sequence(scores)

        self.assertEqual(len(events), 2, "Hệ thống phải hồi phục và nhận diện thành công lần gọi thứ 2!")
        self.assertEqual(events[0].window_index, 1)
        self.assertEqual(events[1].window_index, 7)

    def test_moving_average_smoothing(self):
        """Kiểm tra chế độ làm mượt điểm số Moving Average."""
        smooth_trigger = TemporalTrigger(
            threshold=0.60,
            consecutive_windows=1,
            smoothing_window=3,
            hop_sec=0.25,
        )
        # Điểm thô: 0.2, 0.8, 0.8
        # Điểm mượt tại t=2: mean(0.2, 0.8, 0.8) = 0.60 -> Đạt ngưỡng kích hoạt
        t0, _ = smooth_trigger.process_score(0.20)
        self.assertFalse(t0)
        t1, _ = smooth_trigger.process_score(0.80)
        self.assertFalse(t1)
        t2, info2 = smooth_trigger.process_score(0.80)
        self.assertTrue(t2)
        self.assertAlmostEqual(info2["smoothed_score"], 0.60, places=2)

    def test_explicit_reset(self):
        """Kiểm tra hàm reset đưa mọi tham số về trạng thái ban đầu."""
        self.trigger.process_score(0.80)
        self.assertEqual(self.trigger.state, TriggerState.CONFIRMING)
        self.assertEqual(self.trigger.consecutive_hits, 1)

        self.trigger.reset()
        self.assertEqual(self.trigger.state, TriggerState.IDLE)
        self.assertEqual(self.trigger.consecutive_hits, 0)
        self.assertEqual(len(self.trigger.events), 0)

    def test_evaluate_temporal_trigger_logic(self):
        """Kiểm tra logic đánh giá tổng hợp đa cửa sổ trượt."""
        from scripts.tune_trigger import evaluate_temporal_trigger

        mock_cached = [
            {"sliding_scores": [0.2, 0.75, 0.80], "true_label": "positive"},
            {"sliding_scores": [0.1, 0.40, 0.20], "true_label": "negative"},
            {"sliding_scores": [0.2, 0.70, 0.15], "true_label": "negative"}, # 1 đỉnh nhọn
        ]

        # Với consecutive_windows = 2, ngưỡng 0.65:
        # positive có 0.75 và 0.80 -> trigger (TP=1)
        # negative 1 toàn điểm thấp -> clean reject (TN=1)
        # negative 2 chỉ có 1 đỉnh 0.70 -> spike rejected (TN=2, FP=0)
        res = evaluate_temporal_trigger(
            cached_samples=mock_cached,
            threshold=0.65,
            consecutive_windows=2,
            cooldown_sec=1.5,
            smoothing_window=1,
        )
        self.assertEqual(res["tp"], 1)
        self.assertEqual(res["fp"], 0)
        self.assertEqual(res["tn"], 2)
        self.assertEqual(res["fn"], 0)
        self.assertEqual(res["recall"], 1.0)
        self.assertEqual(res["precision"], 1.0)


if __name__ == "__main__":
    unittest.main()
