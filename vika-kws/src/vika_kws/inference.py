"""
Module Suy Luận KWS Độc Lập Cho PC Runtime (Milestone 13).
Cung cấp engine suy luận thời gian thực cho từ khóa ViKa:
1. Nạp mô hình ONNX FP32 hoặc INT8 (onnxruntime) hoặc PyTorch.
2. Tích hợp Energy / VAD Gate chống suy đoán sai khi im lặng hoàn toàn (Silent Audio).
3. Trích xuất đặc trưng Log-Mel Spectrogram chuẩn xác.
4. Điều khiển chuỗi thời gian bằng TemporalTrigger (Chống rung chattering, Cooldown 1.5s).
5. Trả về điểm số, thời điểm kích hoạt, độ trễ và trực quan hóa ASCII timeline.
"""

import os
import sys
import time
import yaml
from typing import Dict, Any, List, Optional, Tuple, Union

import numpy as np

# Thiết lập đường dẫn import
VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC_DIR = os.path.join(VIKA_ROOT, "src")
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

from vika_kws.audio import load_wav
from vika_kws.features import extract_features
from vika_kws.trigger import TemporalTrigger, TriggerState, WakeEvent


def softmax(x: np.ndarray) -> np.ndarray:
    """Hàm Softmax tính xác suất từ logits nhị phân."""
    e_x = np.exp(x - np.max(x, axis=-1, keepdims=True))
    return e_x / np.sum(e_x, axis=-1, keepdims=True)


class KWSInferenceEngine:
    """
    Engine suy luận KWS độc lập trên PC (PC Deployment Runtime).
    Mô phỏng chính xác luồng xử lý tín hiệu và trigger của firmware ESP32-S3.
    """
    def __init__(
        self,
        model_path: Optional[str] = None,
        config_path: Optional[str] = None,
        vad_threshold_rms: float = 0.02,
        base_dir: str = VIKA_ROOT,
    ):
        """
        :param model_path: Đường dẫn file mô hình (.onnx hoặc .pt).
        :param config_path: Đường dẫn file configs/trigger.yaml.
        :param vad_threshold_rms: Ngưỡng năng lượng RMS tối thiểu để kích hoạt mạng nơ-ron.
        :param base_dir: Thư mục gốc vika-kws.
        """
        self.base_dir = base_dir
        self.vad_threshold_rms = vad_threshold_rms

        # 1. Xác định đường dẫn mô hình mặc định (Ưu tiên INT8 quantized, sau đó FP32)
        if model_path is None:
            int8_cand = os.path.join(base_dir, "artifacts", "model_quantized.onnx")
            fp32_cand = os.path.join(base_dir, "artifacts", "model.onnx")
            pt_cand = os.path.join(base_dir, "artifacts", "augmented_model.pt")
            if os.path.exists(int8_cand):
                self.model_path = int8_cand
            elif os.path.exists(fp32_cand):
                self.model_path = fp32_cand
            elif os.path.exists(pt_cand):
                self.model_path = pt_cand
            else:
                raise FileNotFoundError(f"[ERROR] Không tìm thấy mô hình KWS trong {base_dir}/artifacts!")
        else:
            self.model_path = os.path.abspath(model_path)

        # 2. Đọc cấu hình trigger
        cfg_p = config_path or os.path.join(base_dir, "configs", "trigger.yaml")
        if os.path.exists(cfg_p):
            with open(cfg_p, "r", encoding="utf-8") as cf:
                raw_cfg = yaml.safe_load(cf)
            t_cfg = raw_cfg.get("trigger", {})
            self.threshold = float(t_cfg.get("threshold", 0.50))
            self.consecutive_windows = int(t_cfg.get("consecutive_windows", 2))
            self.cooldown_sec = float(t_cfg.get("cooldown_sec", 1.5))
            self.reset_threshold = float(t_cfg.get("reset_threshold", 0.35))
            self.hop_sec = float(t_cfg.get("hop_sec", 0.25))
            self.smoothing_window = int(t_cfg.get("smoothing_window", 2))
        else:
            self.threshold = 0.50
            self.consecutive_windows = 2
            self.cooldown_sec = 1.5
            self.reset_threshold = 0.35
            self.hop_sec = 0.25
            self.smoothing_window = 2

        # 3. Khởi tạo bộ kích hoạt thời gian
        self.trigger = TemporalTrigger(
            threshold=self.threshold,
            consecutive_windows=self.consecutive_windows,
            cooldown_sec=self.cooldown_sec,
            reset_threshold=self.reset_threshold,
            hop_sec=self.hop_sec,
            smoothing_window=self.smoothing_window,
        )

        # 4. Nạp Backend suy luận
        self._init_backend()

    def _init_backend(self) -> None:
        """Khởi tạo phiên suy luận dựa trên định dạng mô hình."""
        ext = os.path.splitext(self.model_path)[1].lower()
        if ext == ".onnx":
            import onnxruntime as ort
            # Thiết lập phiên ONNX tối ưu CPU
            opts = ort.SessionOptions()
            opts.intra_op_num_threads = 1
            opts.inter_op_num_threads = 1
            opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
            self.session = ort.InferenceSession(self.model_path, sess_options=opts)
            self.input_name = self.session.get_inputs()[0].name
            self.backend = "onnx"
        elif ext == ".pt":
            import torch
            from vika_kws.model import DSCNNSmall
            self.pt_model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
            cp = torch.load(self.model_path, map_location="cpu", weights_only=True)
            sd = cp["model_state_dict"] if "model_state_dict" in cp else cp
            self.pt_model.load_state_dict(sd)
            self.pt_model.eval()
            self.backend = "pytorch"
        elif ext == ".tflite":
            # Ghi nhận model TFLite định dạng FlatBuffers
            self.backend = "tflite_flatbuffers"
            # Nếu có ONNX INT8 tương đương, dùng làm runtime backend
            int8_onnx = os.path.join(os.path.dirname(self.model_path), "model_quantized.onnx")
            if os.path.exists(int8_onnx):
                import onnxruntime as ort
                self.session = ort.InferenceSession(int8_onnx)
                self.input_name = self.session.get_inputs()[0].name
                self.backend = "onnx_quantized_for_tflite"
            else:
                raise RuntimeError("Yêu cầu file model_quantized.onnx đi kèm để chạy inference trên PC.")
        else:
            raise ValueError(f"Định dạng mô hình không được hỗ trợ: {self.model_path}")

    def predict_window(self, audio_window: np.ndarray) -> Dict[str, Any]:
        """
        Dự đoán xác suất từ khóa ViKa cho 1 cửa sổ âm thanh đơn lẻ (1.0 giây = 16,000 mẫu).
        
        :param audio_window: Mảng 1D float32 độ dài 16,000 mẫu.
        :return: Dict chứa xác suất `score`, năng lượng `rms`, cờ `vad_active` và độ trễ.
        """
        t0 = time.perf_counter()

        # 1. Tính toán năng lượng RMS (VAD / Energy Gate)
        rms = float(np.sqrt(np.mean(audio_window ** 2)))
        if rms < self.vad_threshold_rms:
            # Âm thanh quá nhỏ hoặc im lặng: Cắt bỏ suy luận NN để tiết kiệm chu kỳ CPU
            # và ngăn chặn tình trạng bias unconstrained trên ma trận zero
            latency = (time.perf_counter() - t0) * 1000.0
            return {
                "score": 0.0,
                "rms": rms,
                "vad_active": False,
                "latency_ms": latency,
                "raw_probs": [1.0, 0.0],
            }

        # 2. Trích xuất đặc trưng Log-Mel Spectrogram (49, 40)
        feats = extract_features(audio_window, sample_rate=16000)
        input_tensor = feats.reshape(1, 1, 49, 40).astype(np.float32)

        # 3. Chạy suy luận
        if "onnx" in self.backend:
            raw_out = self.session.run(None, {self.input_name: input_tensor})[0]
            probs = softmax(raw_out[0])
            score = float(probs[1])
        else:
            import torch
            with torch.no_grad():
                out = self.pt_model(torch.from_numpy(input_tensor)).numpy()
                probs = softmax(out[0])
                score = float(probs[1])

        latency = (time.perf_counter() - t0) * 1000.0
        return {
            "score": score,
            "rms": rms,
            "vad_active": True,
            "latency_ms": latency,
            "raw_probs": [float(probs[0]), float(probs[1])],
        }

    def process_audio(
        self,
        audio: np.ndarray,
        sample_rate: int = 16000,
        hop_sec: Optional[float] = None,
    ) -> Dict[str, Any]:
        """
        Xử lý toàn bộ dòng âm thanh liên tục qua cơ chế Sliding Window.
        
        :param audio: Mảng âm thanh 1D float32.
        :param sample_rate: Tần số lấy mẫu (kỳ vọng 16000).
        :param hop_sec: Độ trượt cửa sổ (mặc định 0.25s / 4000 mẫu).
        :return: Báo cáo chi tiết sự kiện đánh thức, điểm số và độ trễ.
        """
        hop = hop_sec or self.hop_sec
        window_size = sample_rate  # 1.0 giây
        hop_samples = int(hop * sample_rate)

        total_samples = len(audio)
        duration_sec = total_samples / float(sample_rate)

        # Nếu audio là đoạn ngắn (<= 1.0s), đệm 0.25s hai đầu để mô phỏng dòng trượt thực tế
        if total_samples <= window_size:
            pad_samples = hop_samples
            audio = np.pad(audio, (pad_samples, pad_samples), mode="constant")
            total_samples = len(audio)

        self.trigger.reset()

        events: List[WakeEvent] = []
        window_records: List[Dict[str, Any]] = []
        total_inf_time = 0.0

        num_hops = max(1, (total_samples - window_size) // hop_samples + 1)

        for i in range(num_hops):
            start = i * hop_samples
            end = start + window_size
            window = audio[start:end]

            win_res = self.predict_window(window)
            score = win_res["score"]
            total_inf_time += win_res["latency_ms"]

            timestamp_sec = round((start + window_size / 2.0) / float(sample_rate), 3)

            # Cập nhật máy trạng thái TemporalTrigger
            is_trig, info = self.trigger.process_score(score, timestamp_sec=timestamp_sec)
            triggered = is_trig
            if is_trig:
                events.append(self.trigger.events[-1])

            window_records.append({
                "window_idx": i,
                "timestamp_sec": timestamp_sec,
                "score": score,
                "rms": win_res["rms"],
                "vad_active": win_res["vad_active"],
                "state": self.trigger.state.value,
                "triggered": triggered,
                "latency_ms": win_res["latency_ms"],
            })

        avg_latency = total_inf_time / max(1, len(window_records))
        return {
            "has_wake_word": len(events) > 0,
            "event_count": len(events),
            "events": events,
            "duration_sec": duration_sec,
            "window_count": len(window_records),
            "avg_latency_ms": avg_latency,
            "total_inference_ms": total_inf_time,
            "backend": self.backend,
            "model_path": self.model_path,
            "window_records": window_records,
        }

    def process_file(self, file_path: str, hop_sec: Optional[float] = None) -> Dict[str, Any]:
        """Đọc file WAV và chạy kiểm thử suy luận toàn diện."""
        audio, sr = load_wav(file_path, target_sr=16000)
        res = self.process_audio(audio, sample_rate=sr, hop_sec=hop_sec)
        res["file_path"] = file_path
        return res

    def render_ascii_timeline(self, result: Dict[str, Any], max_rows: int = 40) -> str:
        """Tạo biểu đồ ASCII trực quan hóa chuỗi điểm số và sự kiện kích hoạt."""
        records = result.get("window_records", [])
        if not records:
            return "Không có dữ liệu cửa sổ."

        lines = [
            "\n" + "-" * 75,
            f"  TRỰC QUAN HÓA SUY LUẬN THEO THỜI GIAN (Hop = {self.hop_sec*1000:.0f}ms, Win = 1.0s)",
            "-" * 75,
            f" Thời gian  | Điểm số ViKa | Đồ thị xác suất (Ngưỡng: {self.threshold:.2f})       | Trạng thái",
            "-" * 75,
        ]

        step = max(1, len(records) // max_rows) if len(records) > max_rows else 1
        for rec in records[::step]:
            t_sec = rec["timestamp_sec"]
            score = rec["score"]
            state = rec["state"]
            trig = " ★ [WAKE!]" if rec["triggered"] else ""

            # Thanh đồ thị xác suất 25 ký tự
            bar_len = int(round(score * 25))
            bar = "█" * bar_len + "░" * (25 - bar_len)

            lines.append(f"  {t_sec:5.2f}s   |    {score:5.3f}    | [{bar}] | {state:<10}{trig}")

        lines.append("-" * 75)
        lines.append(f"  => Tổng sự kiện Wake: {result['event_count']} | Độ trễ trung bình: {result['avg_latency_ms']:.2f} ms\n")
        return "\n".join(lines)
