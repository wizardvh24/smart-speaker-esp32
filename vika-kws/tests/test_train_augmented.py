"""
Unit tests cho quy trình huấn luyện Augmented KWS và sinh audio preview (Milestone 8).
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
from vika_kws.augment import AudioAugmenter
from scripts.train_augmented import AugmentedKWSDataset, train_augmented_kws
from scripts.augment_data import generate_augmented_preview


class TestTrainAugmentedModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_train_aug")
        self.audio_dir = os.path.join(self.test_dir, "audio")
        self.output_dir = os.path.join(self.test_dir, "artifacts")
        self.preview_dir = os.path.join(self.test_dir, "preview")
        os.makedirs(self.audio_dir, exist_ok=True)
        os.makedirs(self.output_dir, exist_ok=True)

        # Tạo file audio và manifest mẫu
        self.wav_files = []
        for i in range(4):
            wav_path = os.path.join(self.audio_dir, f"sample_{i}.wav")
            audio = 0.5 * np.sin(2 * np.pi * 440.0 * np.linspace(0, 1.0, 16000))
            save_wav(wav_path, audio.astype(np.float32), sample_rate=16000)
            self.wav_files.append(f"audio/sample_{i}.wav")

        self.train_manifest = os.path.join(self.test_dir, "train.csv")
        self.val_manifest = os.path.join(self.test_dir, "val.csv")

        self.train_entries = [
            ManifestEntry(self.wav_files[0], "positive", "spk_01", contains_vika=True),
            ManifestEntry(self.wav_files[1], "negative", "spk_01", contains_vika=False),
        ]
        self.val_entries = [
            ManifestEntry(self.wav_files[2], "positive", "spk_02", contains_vika=True),
            ManifestEntry(self.wav_files[3], "negative", "spk_02", contains_vika=False),
        ]
        save_manifest(self.train_manifest, self.train_entries)
        save_manifest(self.val_manifest, self.val_entries)

        # Cấu hình augmentation mini
        self.aug_cfg_path = os.path.join(self.test_dir, "augmentation.yaml")
        with open(self.aug_cfg_path, "w", encoding="utf-8") as f:
            f.write("""
augmentation:
  enabled: true
  sample_rate: 16000
  time_shift:
    enabled: true
    max_shift_ms: 50.0
    mode: "zero_pad"
    probability: 0.5
  gain:
    enabled: true
    min_gain: 0.8
    max_gain: 1.2
    clip_limit: 0.99
    probability: 0.5
  noise:
    enabled: true
    snr_db_min: 15.0
    snr_db_max: 20.0
    noise_types: ["gaussian"]
    probability: 0.5
  spec_augment:
    enabled: true
    max_time_mask: 2
    max_freq_mask: 2
    num_time_masks: 1
    num_freq_masks: 1
    probability: 0.5
""")

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_augmented_kws_dataset(self):
        """Kiểm tra AugmentedKWSDataset nạp và trả về tensor chuẩn xác."""
        augmenter = AudioAugmenter(seed=42)
        dataset = AugmentedKWSDataset(self.train_entries, base_dir=self.test_dir, augmenter=augmenter)
        self.assertEqual(len(dataset), 2)

        feat_tensor, label = dataset[0]
        self.assertEqual(feat_tensor.shape, (1, 49, 40))
        self.assertEqual(label, 1)

    def test_train_augmented_end_to_end(self):
        """Kiểm thử chu trình train_augmented_kws mini end-to-end 2 epochs."""
        res = train_augmented_kws(
            train_manifest=self.train_manifest,
            val_manifest=self.val_manifest,
            base_dir=self.test_dir,
            output_dir=self.output_dir,
            augmentation_config_path=self.aug_cfg_path,
            epochs=2,
            batch_size=2,
            lr=0.01,
            seed=42,
        )

        self.assertIn("best_epoch", res)
        self.assertTrue(os.path.exists(res["checkpoint_path"]))
        self.assertTrue(os.path.exists(res["report_path"]))

    def test_generate_augmented_preview(self):
        """Kiểm tra xuất file xem trước và QA tín hiệu."""
        res = generate_augmented_preview(
            train_manifest=self.train_manifest,
            output_dir=self.preview_dir,
            base_dir=self.test_dir,
            num_samples=1,
            seed=42,
        )
        self.assertTrue(os.path.exists(self.preview_dir))
        self.assertGreater(res["generated_count"], 0)


if __name__ == "__main__":
    unittest.main()
