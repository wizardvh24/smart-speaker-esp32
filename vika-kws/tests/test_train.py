"""
Unit tests cho module huấn luyện Baseline KWS (Milestone 7).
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
from scripts.train import compute_metrics, KWSDataset, train_kws


class TestTrainModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_train")
        self.audio_dir = os.path.join(self.test_dir, "audio")
        self.output_dir = os.path.join(self.test_dir, "artifacts")
        os.makedirs(self.audio_dir, exist_ok=True)
        os.makedirs(self.output_dir, exist_ok=True)

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_compute_metrics(self):
        """Kiểm tra độ chính xác của các chỉ số Accuracy, Precision, Recall, F1."""
        y_true = np.array([1, 1, 0, 0, 1])
        y_pred = np.array([1, 0, 0, 1, 1])

        metrics = compute_metrics(y_true, y_pred)
        # TP=2, FP=1, FN=1, TN=1 -> Acc = 3/5 = 0.6
        self.assertEqual(metrics["tp"], 2)
        self.assertEqual(metrics["fp"], 1)
        self.assertEqual(metrics["fn"], 1)
        self.assertEqual(metrics["tn"], 1)
        self.assertAlmostEqual(metrics["accuracy"], 0.6)
        self.assertAlmostEqual(metrics["precision"], 2 / 3, places=3)
        self.assertAlmostEqual(metrics["recall"], 2 / 3, places=3)

    def test_train_kws_end_to_end(self):
        """Kiểm thử chu trình huấn luyện end-to-end 2 epoch trên tập mini."""
        # Tạo 4 file WAV mẫu 16kHz
        wav_files = []
        for i in range(4):
            wav_path = os.path.join(self.audio_dir, f"sample_{i}.wav")
            audio = 0.5 * np.sin(2 * np.pi * 440.0 * np.linspace(0, 1.0, 16000))
            save_wav(wav_path, audio.astype(np.float32), sample_rate=16000)
            wav_files.append(f"audio/sample_{i}.wav")

        train_manifest = os.path.join(self.test_dir, "train.csv")
        val_manifest = os.path.join(self.test_dir, "val.csv")

        train_entries = [
            ManifestEntry(wav_files[0], "positive", "spk_01", contains_vika=True),
            ManifestEntry(wav_files[1], "negative", "spk_01", contains_vika=False),
        ]
        val_entries = [
            ManifestEntry(wav_files[2], "positive", "spk_02", contains_vika=True),
            ManifestEntry(wav_files[3], "negative", "spk_02", contains_vika=False),
        ]
        save_manifest(train_manifest, train_entries)
        save_manifest(val_manifest, val_entries)

        res = train_kws(
            train_manifest=train_manifest,
            val_manifest=val_manifest,
            base_dir=self.test_dir,
            output_dir=self.output_dir,
            epochs=2,
            batch_size=2,
            lr=0.01,
            seed=42,
        )

        self.assertIn("best_epoch", res)
        self.assertTrue(os.path.exists(res["checkpoint_path"]))
        self.assertTrue(os.path.exists(res["report_path"]))


if __name__ == "__main__":
    unittest.main()
