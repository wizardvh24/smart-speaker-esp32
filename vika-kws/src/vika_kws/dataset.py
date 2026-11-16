"""
Module quản lý dữ liệu, định nghĩa cấu trúc Manifest và bộ kiểm tra tính toàn vẹn (Validation).
Tuân thủ chuẩn manifest 8 trường theo tài liệu Vika_plan.md.
"""

import os
import csv
import hashlib
from typing import List, Dict, Any, Optional, Tuple
import soundfile as sf
import numpy as np


VALID_LABELS = {"positive", "negative", "silence", "noise"}
VALID_ACCENTS = {"north", "central", "south", "english", "none", "unknown"}
VALID_SOURCES = {"human", "tts", "musan", "esc50", "synthetic", "other"}
VALID_SPLITS = {"train", "validation", "test", "unassigned"}

MANIFEST_COLUMNS = [
    "path",
    "label",
    "speaker_id",
    "accent",
    "source",
    "phrase",
    "contains_vika",
    "split",
]


class ManifestEntry:
    """Đại diện cho một bản ghi mẫu âm thanh trong tệp Manifest."""

    def __init__(
        self,
        path: str,
        label: str,
        speaker_id: str,
        accent: str = "unknown",
        source: str = "human",
        phrase: str = "",
        contains_vika: bool = False,
        split: str = "unassigned",
    ):
        self.path = path.strip().replace("\\", "/")
        self.label = label.strip().lower()
        self.speaker_id = speaker_id.strip()
        self.accent = accent.strip().lower()
        self.source = source.strip().lower()
        self.phrase = phrase.strip()
        self.contains_vika = (
            contains_vika
            if isinstance(contains_vika, bool)
            else str(contains_vika).lower() in ("true", "1", "yes")
        )
        self.split = split.strip().lower()

    def to_dict(self) -> Dict[str, Any]:
        return {
            "path": self.path,
            "label": self.label,
            "speaker_id": self.speaker_id,
            "accent": self.accent,
            "source": self.source,
            "phrase": self.phrase,
            "contains_vika": str(self.contains_vika).lower(),
            "split": self.split,
        }


def load_manifest(manifest_path: str) -> List[ManifestEntry]:
    """
    Đọc tệp Manifest CSV và trả về danh sách các bản ghi ManifestEntry.
    """
    if not os.path.exists(manifest_path):
        raise FileNotFoundError(f"Manifest file not found: {manifest_path}")

    entries = []
    with open(manifest_path, "r", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            if not row or not any(row.values()):
                continue
            entry = ManifestEntry(
                path=row.get("path", ""),
                label=row.get("label", ""),
                speaker_id=row.get("speaker_id", ""),
                accent=row.get("accent", "unknown"),
                source=row.get("source", "human"),
                phrase=row.get("phrase", ""),
                contains_vika=row.get("contains_vika", "false"),
                split=row.get("split", "unassigned"),
            )
            entries.append(entry)

    return entries


def save_manifest(manifest_path: str, entries: List[ManifestEntry]) -> str:
    """
    Lưu danh sách bản ghi ManifestEntry ra file CSV chuẩn.
    """
    os.makedirs(os.path.dirname(os.path.abspath(manifest_path)), exist_ok=True)
    with open(manifest_path, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=MANIFEST_COLUMNS)
        writer.writeheader()
        for e in entries:
            writer.writerow(e.to_dict())

    return manifest_path


def validate_manifest(
    entries: List[ManifestEntry],
    base_dir: Optional[str] = None,
    check_audio_files: bool = True,
) -> Tuple[bool, List[str], List[str]]:
    """
    Kiểm tra toàn diện tính toàn vẹn của tập Manifest:
    - Phát hiện tệp không tồn tại
    - Phát hiện nhãn sai, speaker_id bị thiếu
    - Kiểm tra xung đột logic giữa label và contains_vika
    - Kiểm tra tệp WAV bị hỏng hoặc sai sample rate
    - Phát hiện trùng lặp đường dẫn hoặc file hash đáng ngờ

    :return: (is_valid: bool, errors: List[str], warnings: List[str])
    """
    errors = []
    warnings = []
    seen_paths = set()
    file_hashes = {}

    for idx, e in enumerate(entries, 1):
        prefix = f"Dòng {idx} [{e.path}]:"

        # 1. Kiểm tra trường bắt buộc
        if not e.path:
            errors.append(f"{prefix} Đường dẫn 'path' bị rỗng!")
            continue

        if e.path in seen_paths:
            errors.append(f"{prefix} Trùng lặp đường dẫn tệp trong manifest!")
        seen_paths.add(e.path)

        if not e.speaker_id:
            errors.append(f"{prefix} Thiếu 'speaker_id' (bắt buộc để chia tập train/val/test)!")

        # 2. Kiểm tra tính hợp lệ của nhãn (Label validation)
        if e.label not in VALID_LABELS:
            errors.append(
                f"{prefix} Nhãn '{e.label}' không hợp lệ! Cho phép: {VALID_LABELS}"
            )

        if e.accent not in VALID_ACCENTS:
            warnings.append(
                f"{prefix} Accent '{e.accent}' không phổ biến (cho phép: {VALID_ACCENTS})"
            )

        if e.source not in VALID_SOURCES:
            warnings.append(
                f"{prefix} Source '{e.source}' chưa chuẩn hóa (cho phép: {VALID_SOURCES})"
            )

        if e.split not in VALID_SPLITS:
            errors.append(
                f"{prefix} Split '{e.split}' không hợp lệ! Cho phép: {VALID_SPLITS}"
            )

        # 3. Kiểm tra logic nhãn & contains_vika
        if e.label == "positive" and not e.contains_vika:
            errors.append(
                f"{prefix} Xung đột logic: nhãn 'positive' nhưng contains_vika=False!"
            )
        elif e.label in ("negative", "silence", "noise") and e.contains_vika:
            errors.append(
                f"{prefix} Xung đột logic: nhãn '{e.label}' nhưng contains_vika=True!"
            )

        # 4. Kiểm tra tệp âm thanh thực tế trên đĩa (nếu bật cờ)
        if check_audio_files:
            real_path = os.path.join(base_dir, e.path) if base_dir else e.path
            if not os.path.exists(real_path):
                errors.append(f"{prefix} Tệp âm thanh không tồn tại trên đĩa: {real_path}")
            else:
                # Kiểm tra đọc WAV bằng soundfile
                try:
                    info = sf.info(real_path)
                    if info.samplerate != 16000:
                        errors.append(
                            f"{prefix} Tần số lấy mẫu sai ({info.samplerate} Hz, yêu cầu 16000 Hz)!"
                        )
                    if info.channels != 1:
                        errors.append(
                            f"{prefix} Số kênh âm thanh sai ({info.channels} kênh, yêu cầu Mono 1 kênh)!"
                        )
                    if info.duration < 0.2:
                        warnings.append(
                            f"{prefix} Tệp âm thanh quá ngắn ({info.duration:.2f}s < 0.2s)!"
                        )

                    # Kiểm tra trùng lặp nội dung dữ liệu (Duplicate content hash)
                    with open(real_path, "rb") as af:
                        content_hash = hashlib.md5(af.read()).hexdigest()
                    if content_hash in file_hashes:
                        warnings.append(
                            f"{prefix} Tệp có nội dung nhị phân trùng hệt với {file_hashes[content_hash]}!"
                        )
                    else:
                        file_hashes[content_hash] = e.path

                except Exception as ex_audio:
                    errors.append(f"{prefix} Tệp WAV bị hỏng hoặc không đọc được: {ex_audio}")

    is_valid = len(errors) == 0
    return is_valid, errors, warnings
