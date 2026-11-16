"""
Module Xử Lý Dự Đoán Theo Thời Gian & Ngưỡng Kích Hoạt KWS (Milestone 10).
Chuyển đổi chuỗi điểm số xác suất từ mô hình thành hành vi đánh thức ổn định:
1. Lọc nhiễu & đỉnh nhọn ngẫu nhiên (Spike Rejection) bằng Consecutive Confirmation hoặc Moving Average.
2. Kiểm soát thời gian Cooldown và cơ chế Refractory chống kích hoạt lặp lại khi người dùng tiếp tục nói.
3. Hỗ trợ xử lý dòng âm thanh liên tục (Streaming Sliding Window).
4. Khóa ngưỡng trong cấu hình, đảm bảo tính ổn định và không hardcode.
"""

from dataclasses import dataclass
from enum import Enum
from typing import List, Optional, Tuple, Dict, Any
import numpy as np


class TriggerState(str, Enum):
    IDLE = "IDLE"                  # Đang lắng nghe chờ từ khóa
    CONFIRMING = "CONFIRMING"      # Đang tích lũy các cửa sổ liên tiếp đạt ngưỡng
    TRIGGERED = "TRIGGERED"        # Vừa phát sự kiện đánh thức
    COOLDOWN = "COOLDOWN"          # Thời gian nghỉ chống kích hoạt kép


@dataclass
class WakeEvent:
    timestamp_sec: float           # Thời điểm phát hiện kích hoạt trong dòng audio
    score: float                   # Điểm xác suất tại thời điểm kích hoạt
    consecutive_count: int         # Số cửa sổ xác nhận liên tiếp
    window_index: int              # Chỉ số cửa sổ trượt


class TemporalTrigger:
    """
    Bộ điều khiển phát hiện từ khóa theo thời gian (Stateful Temporal Trigger).
    """
    def __init__(
        self,
        threshold: float = 0.65,
        consecutive_windows: int = 2,
        cooldown_sec: float = 1.5,
        reset_threshold: float = 0.35,
        hop_sec: float = 0.25,
        smoothing_window: int = 1,
    ):
        """
        :param threshold: Ngưỡng xác suất tối thiểu để coi là phát hiện ViKa.
        :param consecutive_windows: Số cửa sổ trượt liên tiếp cần vượt ngưỡng (>= threshold).
        :param cooldown_sec: Thời gian nghỉ (giây) sau khi kích hoạt, ngăn kích hoạt lặp.
        :param reset_threshold: Điểm số phải giảm xuống dưới mức này hoặc hết cooldown để về IDLE.
        :param hop_sec: Độ dịch cửa sổ trượt thời gian (mặc định 250ms @ 16kHz).
        :param smoothing_window: Số cửa sổ để tính trung bình trượt làm mượt điểm số (1 = tắt).
        """
        self.threshold = threshold
        self.consecutive_windows = max(1, consecutive_windows)
        self.cooldown_sec = cooldown_sec
        self.reset_threshold = reset_threshold
        self.hop_sec = hop_sec
        self.smoothing_window = max(1, smoothing_window)

        self.reset()

    def reset(self) -> None:
        """Khôi phục trạng thái bộ kích hoạt về ban đầu."""
        self.state = TriggerState.IDLE
        self.consecutive_hits = 0
        self.recent_scores: List[float] = []
        self.cooldown_remaining_sec = 0.0
        self.current_time_sec = 0.0
        self.window_index = 0
        self.events: List[WakeEvent] = []

    def get_smoothed_score(self, raw_score: float) -> float:
        """Tính toán điểm số sau khi làm mượt."""
        self.recent_scores.append(raw_score)
        if len(self.recent_scores) > self.smoothing_window:
            self.recent_scores.pop(0)
        return float(np.mean(self.recent_scores))

    def process_score(
        self,
        raw_score: float,
        timestamp_sec: Optional[float] = None,
    ) -> Tuple[bool, Dict[str, Any]]:
        """
        Xử lý điểm số của một cửa sổ âm thanh mới.

        :param raw_score: Xác suất từ khóa [0.0, 1.0] trả về từ mô hình.
        :param timestamp_sec: Thời gian tương ứng (nếu None, tự tăng theo hop_sec).
        :return: (is_triggered, status_info)
        """
        if timestamp_sec is not None:
            self.current_time_sec = timestamp_sec
        else:
            self.current_time_sec = self.window_index * self.hop_sec

        smoothed_score = self.get_smoothed_score(raw_score)
        is_triggered = False

        # Cập nhật thời gian cooldown
        if self.cooldown_remaining_sec > 0:
            self.cooldown_remaining_sec -= self.hop_sec
            if self.cooldown_remaining_sec < 0:
                self.cooldown_remaining_sec = 0

        # Máy trạng thái hữu hạn (State Machine)
        if self.state == TriggerState.COOLDOWN:
            # Chỉ thoát Cooldown khi hết thời gian nghỉ VÀ điểm số đã hạ nhiệt
            if self.cooldown_remaining_sec <= 0 and smoothed_score <= self.reset_threshold:
                self.state = TriggerState.IDLE
                self.consecutive_hits = 0

        elif self.state in [TriggerState.IDLE, TriggerState.CONFIRMING]:
            if smoothed_score >= self.threshold:
                self.consecutive_hits += 1
                if self.consecutive_hits >= self.consecutive_windows:
                    # KÍCH HOẠT THÀNH CÔNG!
                    self.state = TriggerState.TRIGGERED
                    is_triggered = True
                    event = WakeEvent(
                        timestamp_sec=round(self.current_time_sec, 3),
                        score=round(smoothed_score, 4),
                        consecutive_count=self.consecutive_hits,
                        window_index=self.window_index,
                    )
                    self.events.append(event)
                    # Chuyển ngay sang trạng thái Cooldown
                    self.state = TriggerState.COOLDOWN
                    self.cooldown_remaining_sec = self.cooldown_sec
                    self.consecutive_hits = 0
                else:
                    self.state = TriggerState.CONFIRMING
            else:
                # Không đạt ngưỡng, nếu điểm thấp dưới reset_threshold thì reset bộ đếm
                if smoothed_score < self.reset_threshold:
                    self.consecutive_hits = 0
                    self.state = TriggerState.IDLE
                else:
                    # Điểm lơ lửng giữa reset_threshold và threshold: giảm nhẹ
                    self.consecutive_hits = max(0, self.consecutive_hits - 1)
                    if self.consecutive_hits == 0:
                        self.state = TriggerState.IDLE

        self.window_index += 1

        info = {
            "window_index": self.window_index - 1,
            "timestamp_sec": round(self.current_time_sec, 3),
            "raw_score": round(raw_score, 4),
            "smoothed_score": round(smoothed_score, 4),
            "state": self.state.value,
            "consecutive_hits": self.consecutive_hits,
            "cooldown_remaining": round(self.cooldown_remaining_sec, 2),
            "triggered": is_triggered,
        }
        return is_triggered, info

    def process_score_sequence(self, scores: List[float]) -> List[WakeEvent]:
        """Xử lý một chuỗi điểm số liên tiếp và trả về danh sách các sự kiện kích hoạt."""
        self.reset()
        events = []
        for s in scores:
            triggered, _ = self.process_score(s)
            if triggered:
                events.append(self.events[-1])
        return events
