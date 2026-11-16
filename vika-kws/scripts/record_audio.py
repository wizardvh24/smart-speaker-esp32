"""
Công cụ ghi âm giọng nói người thật tương tác (Milestone 4).
Hỗ trợ kiểm tra chất lượng âm thanh thời gian thực (RMS, Peak, Clipping),
tự động gắn nhãn và cập nhật tệp Manifest CSV chuẩn hóa.
"""

import os
import sys
import json
import time
import hashlib
import argparse
from typing import List, Dict, Any, Optional

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import numpy as np
from vika_kws.audio import save_wav, calculate_signal_stats
from vika_kws.dataset import ManifestEntry, load_manifest, save_manifest, validate_manifest


def record_microphone(duration_sec: float, sample_rate: int = 16000) -> np.ndarray:
    """Thu âm trực tiếp từ microphone bằng sounddevice."""
    try:
        import sounddevice as sd
    except ImportError:
        raise ImportError("Cần cài đặt thư viện sounddevice: pip install sounddevice")

    num_samples = int(duration_sec * sample_rate)
    recording = sd.rec(num_samples, samplerate=sample_rate, channels=1, dtype="float32")
    sd.wait()
    return recording.flatten()


def generate_mock_audio(phrase: str, duration_sec: float = 2.0, sample_rate: int = 16000) -> np.ndarray:
    """Tạo tín hiệu âm thanh giả lập (dành cho chế độ kiểm thử tự động CI/CD)."""
    t = np.linspace(0, duration_sec, int(duration_sec * sample_rate), endpoint=False, dtype=np.float32)
    # Tần số cơ bản thay đổi nhẹ theo câu
    base_freq = 300.0 + (hash(phrase) % 150)
    audio = 0.5 * np.sin(2 * np.pi * base_freq * t)
    audio += 0.2 * np.sin(2 * np.pi * (base_freq * 1.5) * t)
    # Thêm một chút nhiễu nền phòng nhỏ
    noise = np.random.normal(0, 0.005, len(audio)).astype(np.float32)
    audio = np.clip(audio + noise, -0.9, 0.9)
    return audio


def main():
    parser = argparse.ArgumentParser(description="Công cụ thu âm giọng nói người thật cho ViKa KWS")
    parser.add_argument("--speaker-id", default=None, help="Mã người nói ẩn danh (vd: spk_north_m01)")
    parser.add_argument("--accent", choices=["north", "central", "south"], default=None, help="Vùng miền")
    parser.add_argument("--prompts", default="vika-kws/data/recording_prompts.json", help="Tệp kịch bản câu đọc")
    parser.add_argument("--duration", type=float, default=2.2, help="Độ dài mỗi lần ghi âm (giây)")
    parser.add_argument("--output-dir", default="vika-kws/data/raw", help="Thư mục lưu file audio")
    parser.add_argument("--manifest", default="vika-kws/data/manifests/human_manifest.csv", help="Manifest đầu ra")
    parser.add_argument("--mock", action="store_true", help="Chế độ giả lập thu âm (không cần mic)")
    parser.add_argument("--auto-accept", action="store_true", help="Tự động chấp nhận take không cần hỏi lại")
    parser.add_argument("--limit", type=int, default=None, help="Giới hạn số câu đọc (dùng cho test)")

    args = parser.parse_args()

    # Nhập thông tin người nói nếu chưa chỉ định qua tham số
    speaker_id = args.speaker_id
    if not speaker_id:
        if args.mock:
            speaker_id = "spk_north_m01"
        else:
            speaker_id = input("Nhập mã người nói (vd: spk_north_m01, spk_south_f02): ").strip()
            while not speaker_id:
                speaker_id = input("Mã người nói không được để trống: ").strip()

    accent = args.accent
    if not accent:
        if args.mock:
            accent = "north"
        else:
            acc_input = input("Chọn vùng miền (1: north (Bắc), 2: central (Trung), 3: south (Nam)): ").strip()
            acc_map = {"1": "north", "2": "central", "3": "south"}
            accent = acc_map.get(acc_input, "north")

    prompts_path = os.path.abspath(args.prompts)
    if not os.path.exists(prompts_path):
        raise FileNotFoundError(f"Không tìm thấy file kịch bản: {prompts_path}")

    with open(prompts_path, "r", encoding="utf-8") as f:
        prompts_data = json.load(f)

    positive_prompts = prompts_data.get("prompts", {}).get("positive", [])
    negative_prompts = prompts_data.get("prompts", {}).get("negative", [])

    all_prompts = []
    for p in positive_prompts:
        all_prompts.append({"phrase": p["phrase"], "label": "positive", "contains_vika": True, "note": p.get("note", "")})
    for p in negative_prompts:
        all_prompts.append({"phrase": p["phrase"], "label": "negative", "contains_vika": False, "note": p.get("note", "")})

    if args.limit and args.limit > 0:
        all_prompts = all_prompts[: args.limit]

    base_raw_dir = os.path.abspath(args.output_dir)
    manifest_path = os.path.abspath(args.manifest)

    existing_entries = []
    existing_paths = set()
    if os.path.exists(manifest_path):
        existing_entries = load_manifest(manifest_path)
        existing_paths = {e.path for e in existing_entries}

    print("\n" + "=" * 65)
    print("      VIKA KWS — CÔNG CỤ THU ÂM GIỌNG NÓI NGƯỜI THẬT")
    print("=" * 65)
    print(f"[*] Người nói: {speaker_id} | Giọng: {accent}")
    print(f"[*] Tổng số câu cần đọc: {len(all_prompts)}")
    print(f"[*] Thời lượng mỗi mẫu: {args.duration:.1f} giây")
    print(f"[*] Chế độ: {'MOCK SIMULATION (CI)' if args.mock else 'MICROPHONE REAL-TIME'}")
    print("=" * 65 + "\n")

    new_entries = []

    for idx, item in enumerate(all_prompts, 1):
        phrase = item["phrase"]
        label = item["label"]
        contains_vika = item["contains_vika"]
        note = item["note"]

        phrase_hash = hashlib.md5(phrase.encode("utf-8")).hexdigest()[:6]
        filename = f"{label}_{speaker_id}_{phrase_hash}.wav"
        rel_path = f"data/raw/{label}/{filename}"
        full_path = os.path.join(base_raw_dir, label, filename)

        if os.path.exists(full_path) and rel_path in existing_paths:
            print(f"[{idx}/{len(all_prompts)}] Bỏ qua '{phrase}' (đã có trên đĩa).")
            continue

        while True:
            print(f"\n-------------------------------------------------------------")
            print(f"Câu [{idx}/{len(all_prompts)}] [{label.upper()}]: \"{phrase}\"")
            if note:
                print(f"Gợi ý: {note}")

            if not args.mock and not args.auto_accept:
                cmd = input("Nhấn [Enter] để bắt đầu thu (hoặc 's' để bỏ qua câu này): ").strip().lower()
                if cmd == "s":
                    print("=> Đã bỏ qua câu này.")
                    break
                print("Đang thu âm... Hãy đọc to, rõ ràng!")

            # Tiến hành ghi âm
            if args.mock:
                audio = generate_mock_audio(phrase, duration_sec=args.duration)
            else:
                audio = record_microphone(duration_sec=args.duration)

            # Kiểm định chất lượng tín hiệu (Audio QA)
            stats = calculate_signal_stats(audio, sample_rate=16000)
            peak = stats["peak"]
            rms = stats["rms"]
            clip_ratio = stats["clipping_ratio"]

            print(f"[*] Kết quả QA: Peak = {peak:.3f} | RMS = {rms:.4f} | Clipping = {clip_ratio:.1%}")

            is_ok = True
            if stats["is_silent"] or rms < 0.005:
                print("  [CẢNH BÁO] Âm thanh quá nhỏ hoặc im lặng! Hãy nói gần mic hơn.")
                is_ok = False
            elif clip_ratio > 0.005 or peak >= 0.99:
                print("  [CẢNH BÁO] Âm thanh bị xén đỉnh (Clipping)! Hãy nói xa mic hơn.")
                is_ok = False
            else:
                print("  [ĐẠT CHUẨN] Mức tín hiệu âm thanh rất tốt!")

            if args.auto_accept or args.mock:
                action = "a"
            else:
                action = input("Chấp nhận lưu mẫu này? ([a]: Chấp nhận, [r]: Thu lại, [s]: Bỏ qua): ").strip().lower()

            if action in ("a", ""):
                save_wav(full_path, audio, sample_rate=16000)
                entry = ManifestEntry(
                    path=rel_path,
                    label=label,
                    speaker_id=speaker_id,
                    accent=accent,
                    source="human",
                    phrase=phrase,
                    contains_vika=contains_vika,
                    split="unassigned",
                )
                new_entries.append(entry)
                existing_paths.add(rel_path)
                print(f"=> Đã lưu thành công: {rel_path}")
                break
            elif action == "r":
                print("=> Chuẩn bị thu lại...")
                continue
            elif action == "s":
                print("=> Đã bỏ qua.")
                break

    all_entries = existing_entries + new_entries
    save_manifest(manifest_path, all_entries)
    print("\n" + "=" * 65)
    print(f"[+] ĐÃ HOÀN TẤT PHIÊN THU ÂM!")
    print(f"[+] Số mẫu mới thêm: {len(new_entries)}")
    print(f"[+] Tổng số mẫu trong manifest: {len(all_entries)}")
    print(f"[+] Tệp manifest đã lưu: {manifest_path}")
    print("=" * 65 + "\n")


if __name__ == "__main__":
    main()
