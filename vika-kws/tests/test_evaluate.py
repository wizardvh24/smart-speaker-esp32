"""
Unit tests cho Module Đánh Giá Tự Động Mô Hình KWS (Milestone 9).
Kiểm tra tính chính xác của:
- Phân nhóm mẫu (categorize_sample)
- Ma trận nhầm lẫn và các chỉ số (Recall, Precision, False Reject, Latency)
- Báo cáo phân nhóm (Subgroup breakdown)
- Luồng đánh giá tự động end-to-end
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import os
import shutil
import unittest
import numpy as np
import torch

from vika_kws.dataset import ManifestEntry, save_manifest
from vika_kws.audio import save_wav
from vika_kws.model import DSCNNSmall
from scripts.evaluate import (
    categorize_sample,
    evaluate_model_on_manifest,
    analyze_subgroups,
    run_evaluation,
)


class TestEvaluateModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_eval")
        self.audio_dir = os.path.join(self.test_dir, "audio")
        self.output_dir = os.path.join(self.test_dir, "artifacts")
        os.makedirs(self.audio_dir, exist_ok=True)
        os.makedirs(self.output_dir, exist_ok=True)

        # Tạo file audio và manifest mẫu
        self.wav_files = []
        for i in range(4):
            wav_path = os.path.join(self.audio_dir, f"sample_{i}.wav")
            audio = 0.5 * np.sin(2 * np.pi * 440.0 * np.linspace(0, 1.0, 16000))
            save_wav(wav_path, audio.astype(np.float32), sample_rate=16000)
            self.wav_files.append(f"audio/sample_{i}.wav")

        self.test_manifest = os.path.join(self.test_dir, "test.csv")
        self.test_entries = [
            ManifestEntry("audio/sample_0.wav", "positive", "spk_south", accent="south", source="human", phrase="ViKa", contains_vika=True),
            ManifestEntry("audio/sample_1.wav", "positive", "spk_south", accent="south", source="human", phrase="Bật đèn đi ViKa", contains_vika=True),
            ManifestEntry("audio/sample_2.wav", "negative", "spk_south", accent="south", source="human", phrase="Vi ca", contains_vika=False),
            ManifestEntry("audio/sample_3.wav", "negative", "spk_south", accent="south", source="human", phrase="Xin chào cả nhà", contains_vika=False),
        ]
        save_manifest(self.test_manifest, self.test_entries)

        # Lưu checkpoint mô hình mẫu
        self.model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
        self.model_path = os.path.join(self.test_dir, "model.pt")
        torch.save({"model_state_dict": self.model.state_dict()}, self.model_path)

        # Cấu hình evaluation
        self.cfg_path = os.path.join(self.test_dir, "evaluation.yaml")
        with open(self.cfg_path, "w", encoding="utf-8") as f:
            f.write("""
targets:
  min_recall: 0.90
  max_false_reject: 0.10
  min_precision: 0.85
  max_latency_ms: 25.0
  max_model_size_kb: 45.0
  max_ram_kb: 40.0
""")

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_categorize_sample(self):
        """Kiểm tra phân loại nhóm từ khóa và negative."""
        e_pos_isolated = ManifestEntry("data/positive_win_head.wav", "positive", "spk_01", phrase="ViKa")
        cat1 = categorize_sample(e_pos_isolated)
        self.assertEqual(cat1["position_group"], "Isolated (Độc lập)")

        e_pos_tail = ManifestEntry("data/positive_win_tail.wav", "positive", "spk_01", phrase="Này ViKa")
        cat2 = categorize_sample(e_pos_tail)
        self.assertEqual(cat2["position_group"], "Tail (Cuối câu)")

        e_neg_confuser = ManifestEntry("data/neg_01.wav", "negative", "spk_01", phrase="Vi ca")
        cat3 = categorize_sample(e_neg_confuser)
        self.assertEqual(cat3["neg_group"], "Confusers (Gần âm)")

        e_neg_normal = ManifestEntry("data/neg_02.wav", "negative", "spk_01", phrase="Bật đèn lên")
        cat4 = categorize_sample(e_neg_normal)
        self.assertEqual(cat4["neg_group"], "Normal Speech (Câu lệnh thường)")

    def test_evaluate_model_on_manifest(self):
        """Kiểm tra suy luận và tính toán ma trận nhầm lẫn."""
        res = evaluate_model_on_manifest(
            model=self.model,
            entries=self.test_entries,
            base_dir=self.test_dir,
            threshold=0.5,
        )
        m = res["metrics"]
        self.assertEqual(m["total_samples"], 4)
        self.assertEqual(m["tp"] + m["fp"] + m["fn"] + m["tn"], 4)
        self.assertGreater(m["avg_latency_ms"], 0.0)

    def test_analyze_subgroups(self):
        """Kiểm tra phân tích báo cáo nhóm con."""
        eval_res = evaluate_model_on_manifest(
            model=self.model,
            entries=self.test_entries,
            base_dir=self.test_dir,
            threshold=0.5,
        )
        subgroups = analyze_subgroups(eval_res["sample_results"])
        self.assertIn("by_source", subgroups)
        self.assertIn("by_position", subgroups)
        self.assertIn("by_negative_type", subgroups)

    def test_run_evaluation_end_to_end(self):
        """Kiểm tra quy trình chạy đánh giá end-to-end sinh báo cáo MD và JSON."""
        res = run_evaluation(
            model_path=self.model_path,
            test_manifest=self.test_manifest,
            base_dir=self.test_dir,
            config_path=self.cfg_path,
            output_dir=self.output_dir,
            threshold=0.5,
        )
        report_file = os.path.join(self.output_dir, "test_evaluation_report.md")
        json_file = os.path.join(self.output_dir, "test_evaluation_results.json")
        self.assertTrue(os.path.exists(report_file))
        self.assertTrue(os.path.exists(json_file))


if __name__ == "__main__":
    unittest.main()
