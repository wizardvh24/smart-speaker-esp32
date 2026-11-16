"""
Script tự động sinh dữ liệu tổng hợp bằng Edge-TTS cho ViKa KWS.
Hỗ trợ tạo các câu thoại chứa ViKa ở các vị trí khác nhau (đầu, giữa, cuối, độc lập)
và tập câu âm tính (phonetic confusers + câu giao tiếp thông thường).
Chuẩn hóa tự động về 16kHz Mono 16-bit PCM và cập nhật Manifest CSV.
"""

import os
import sys
import io
import math
import yaml
import time
import asyncio
import hashlib
import argparse
from typing import List, Dict, Any, Optional, Tuple

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

# Thêm thư mục src vào sys.path để import các module vika_kws
SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import numpy as np
import soundfile as sf
from scipy import signal
import edge_tts

from vika_kws.audio import save_wav, calculate_signal_stats
from vika_kws.dataset import ManifestEntry, load_manifest, save_manifest, validate_manifest


def resample_to_16k(audio: np.ndarray, orig_sr: int) -> np.ndarray:
    """Chuyển đổi tần số lấy mẫu về đúng 16000 Hz bằng Polyphase filter."""
    if orig_sr == 16000:
        return audio.astype(np.float32)

    gcd = math.gcd(int(orig_sr), 16000)
    up = 16000 // gcd
    down = int(orig_sr) // gcd
    resampled = signal.resample_poly(audio, up, down).astype(np.float32)
    return resampled


def is_vietnamese_text(text: str) -> bool:
    """Kiểm tra xem câu có chứa ký tự tiếng Việt có dấu hay không."""
    vn_chars = set("áàảãạăắằẳẵặâấầẩẫậéèẻẽẹêếềểễệíìỉĩịóòỏõọôốồổỗộơớờởỡợúùủũụưứừửữựýỳỷỹỵđÁÀẢÃẠĂẮẰẲẴẶÂẤẦẨẪẬÉÈẺẼẸÊẾỀỂỄỆÍÌỈĨỊÓÒỎÕỌÔỐỒỔỖỘƠỚỜỞỠỢÚÙỦŨỤƯỨỪỬỮỰÝỲỶỸỴĐ")
    return any(c in vn_chars for c in text)


async def _stream_audio_bytes(communicate: edge_tts.Communicate) -> bytes:
    """Đọc dữ liệu nhị phân từ stream của Edge-TTS."""
    audio_bytes = b""
    async for chunk in communicate.stream():
        if chunk["type"] == "audio":
            audio_bytes += chunk["data"]
    return audio_bytes


async def synthesize_one(
    text: str,
    voice: str,
    rate: str = "+0%",
    pitch: str = "+0Hz",
    max_retries: int = 3,
) -> Optional[Tuple[np.ndarray, int]]:
    """
    Sinh âm thanh từ văn bản sử dụng Edge-TTS, có cơ chế timeout và tự động thử lại khi lỗi mạng.
    """
    for attempt in range(1, max_retries + 1):
        try:
            communicate = edge_tts.Communicate(text, voice, rate=rate, pitch=pitch)
            # Giới hạn thời gian chờ tối đa 12 giây để chống treo kết nối websocket
            audio_bytes = await asyncio.wait_for(_stream_audio_bytes(communicate), timeout=12.0)

            if not audio_bytes:
                raise ValueError("Không nhận được dữ liệu âm thanh từ Edge-TTS")

            # Đọc audio bằng soundfile
            audio_data, sr = sf.read(io.BytesIO(audio_bytes), dtype="float32")

            # Chuyển về Mono nếu cần
            if audio_data.ndim > 1:
                audio_data = np.mean(audio_data, axis=1)

            # Resample về 16kHz
            audio_16k = resample_to_16k(audio_data, sr)

            # Peak normalize về 0.85 để âm lượng đồng đều và tránh clipping
            peak = np.max(np.abs(audio_16k))
            if peak > 0.001:
                audio_16k = (audio_16k / peak) * 0.85

            return audio_16k, 16000

        except Exception as e:
            if attempt == max_retries:
                print(f"  [ERROR] Thất bại sau {max_retries} lần thử [{voice}] '{text}': {e}", flush=True)
                return None
            await asyncio.sleep(1.0 * attempt)

    return None


async def run_generation(args: argparse.Namespace):
    """Quy trình tổng thể sinh dữ liệu TTS theo cấu hình."""
    config_path = os.path.abspath(args.config)
    if not os.path.exists(config_path):
        raise FileNotFoundError(f"Không tìm thấy tệp cấu hình: {config_path}")

    with open(config_path, "r", encoding="utf-8") as f:
        cfg = yaml.safe_load(f)

    voices = cfg.get("voices", [])
    rates = cfg.get("rates", ["+0%"])
    pitches = cfg.get("pitches", ["+0Hz"])
    prompts_cfg = cfg.get("prompts", {})

    positive_groups = prompts_cfg.get("positive", {})
    negative_groups = prompts_cfg.get("negative", {})

    base_raw_dir = os.path.abspath(args.output_dir)
    pos_dir = os.path.join(base_raw_dir, "positive")
    neg_dir = os.path.join(base_raw_dir, "negative")
    os.makedirs(pos_dir, exist_ok=True)
    os.makedirs(neg_dir, exist_ok=True)

    manifest_path = os.path.abspath(args.manifest)
    existing_entries: List[ManifestEntry] = []
    existing_paths = set()
    if os.path.exists(manifest_path):
        existing_entries = load_manifest(manifest_path)
        existing_paths = {e.path for e in existing_entries}
        print(f"[*] Đã tải manifest hiện có với {len(existing_entries)} bản ghi.")

    # Lập danh sách công việc cần sinh
    tasks = []

    # 1. Nhóm Positive (có chứa ViKa)
    for pos_type, phrase_list in positive_groups.items():
        if args.limit_per_group and args.limit_per_group > 0:
            phrase_list = phrase_list[: args.limit_per_group]
        for phrase in phrase_list:
            for v in voices:
                # Nếu giọng tiếng Anh, chỉ đọc câu tiếng Anh hoặc từ không dấu
                if v["accent"] == "english" and is_vietnamese_text(phrase):
                    continue
                # Chọn tổ hợp rate và pitch
                rate_list = rates if not args.fast_mode else ["+0%"]
                pitch_list = pitches if not args.fast_mode else ["+0Hz"]
                for r in rate_list:
                    for p in pitch_list:
                        # Rút gọn để tránh bùng nổ tổ hợp quá mức nếu không cần
                        if r != "+0%" and p != "+0%":
                            continue
                        tasks.append({
                            "label": "positive",
                            "pos_type": pos_type,
                            "phrase": phrase,
                            "voice": v["name"],
                            "speaker_id": v["speaker_id"],
                            "accent": v["accent"],
                            "gender": v.get("gender", "unknown"),
                            "rate": r,
                            "pitch": p,
                            "contains_vika": True,
                        })

    # 2. Nhóm Negative (không chứa ViKa)
    for neg_type, phrase_list in negative_groups.items():
        if args.limit_per_group and args.limit_per_group > 0:
            phrase_list = phrase_list[: args.limit_per_group]
        for phrase in phrase_list:
            for v in voices:
                if v["accent"] == "english" and is_vietnamese_text(phrase):
                    continue
                rate_list = rates if not args.fast_mode else ["+0%"]
                pitch_list = pitches if not args.fast_mode else ["+0Hz"]
                for r in rate_list:
                    for p in pitch_list:
                        if r != "+0%" and p != "+0%":
                            continue
                        tasks.append({
                            "label": "negative",
                            "pos_type": neg_type,
                            "phrase": phrase,
                            "voice": v["name"],
                            "speaker_id": v["speaker_id"],
                            "accent": v["accent"],
                            "gender": v.get("gender", "unknown"),
                            "rate": r,
                            "pitch": p,
                            "contains_vika": False,
                        })

    total_tasks = len(tasks)
    print(f"\n=================================================================")
    print(f"   VIKA KWS — TIẾN HÀNH SINH TẬP DỮ LIỆU TỔNG HỢP (EDGE-TTS)")
    print(f"=================================================================")
    print(f"[*] Tổng số mẫu âm thanh trong danh mục: {total_tasks}")
    print(f"[*] Thư mục lưu audio: {base_raw_dir}")
    print(f"[*] Tệp manifest kết xuất: {manifest_path}")

    if args.dry_run:
        print("[*] Chế độ DRY-RUN bật: Không thực hiện tải hay ghi đĩa.")
        return

    new_entries: List[ManifestEntry] = []
    generated_count = 0
    skipped_count = 0
    failed_count = 0

    stats_by_label = {"positive": 0, "negative": 0}
    stats_by_position = {"isolated": 0, "head": 0, "middle": 0, "tail": 0, "phonetic_confusers": 0, "conversational": 0}
    stats_by_speaker = {}

    start_time = time.time()

    for idx, item in enumerate(tasks, 1):
        # Tạo định danh hash duy nhất cho file
        unique_key = f"{item['voice']}_{item['phrase']}_{item['rate']}_{item['pitch']}"
        file_hash = hashlib.md5(unique_key.encode("utf-8")).hexdigest()[:8]
        filename = f"{item['label']}_{item['speaker_id']}_{file_hash}.wav"
        rel_path = f"data/raw/{item['label']}/{filename}"
        full_path = os.path.join(base_raw_dir, item["label"], filename)

        # Kiểm tra nếu file đã có trên đĩa và trong manifest
        if os.path.exists(full_path) and rel_path in existing_paths:
            skipped_count += 1
            stats_by_label[item["label"]] += 1
            pos_t = item["pos_type"]
            stats_by_position[pos_t] = stats_by_position.get(pos_t, 0) + 1
            spk = item["speaker_id"]
            stats_by_speaker[spk] = stats_by_speaker.get(spk, 0) + 1
            continue

        # Tiến hành tổng hợp âm thanh
        audio_res = await synthesize_one(
            text=item["phrase"],
            voice=item["voice"],
            rate=item["rate"],
            pitch=item["pitch"],
        )

        if audio_res is None:
            failed_count += 1
            continue

        audio_16k, sr = audio_res
        save_wav(full_path, audio_16k, sample_rate=sr)

        entry = ManifestEntry(
            path=rel_path,
            label=item["label"],
            speaker_id=item["speaker_id"],
            accent=item["accent"],
            source="tts",
            phrase=item["phrase"],
            contains_vika=item["contains_vika"],
            split="unassigned",
        )
        new_entries.append(entry)
        existing_paths.add(rel_path)
        generated_count += 1

        stats_by_label[item["label"]] += 1
        pos_t = item["pos_type"]
        stats_by_position[pos_t] = stats_by_position.get(pos_t, 0) + 1
        spk = item["speaker_id"]
        stats_by_speaker[spk] = stats_by_speaker.get(spk, 0) + 1

        if idx % 10 == 0 or idx == total_tasks:
            print(f"  [{idx}/{total_tasks}] Đã xử lý (Mới: {generated_count}, Bỏ qua: {skipped_count}, Lỗi: {failed_count})", flush=True)

        # Giãn cách nhỏ để tôn trọng rate limit của Edge-TTS
        await asyncio.sleep(0.05)

    # Hợp nhất và lưu lại manifest CSV
    all_entries = existing_entries + new_entries
    save_manifest(manifest_path, all_entries)
    print(f"\n[+] Đã cập nhật tệp Manifest thành công: {manifest_path} (Tổng: {len(all_entries)} bản ghi)")

    # Kiểm định lại manifest vừa lưu
    workspace_root = os.path.abspath(os.path.join(base_raw_dir, "..", ".."))
    is_valid, errs, warns = validate_manifest(all_entries, base_dir=workspace_root, check_audio_files=True)
    if is_valid:
        print("[+] KIỂM ĐỊNH MANIFEST: 100% HỢP LỆ (0 lỗi)")
    else:
        print(f"[-] CẢNH BÁO KIỂM ĐỊNH: Phát hiện {len(errs)} lỗi:")
        for err in errs[:5]:
            print(f"    {err}")

    # Tạo báo cáo Markdown tổng kết
    elapsed = time.time() - start_time
    report_content = f"""# Báo Cáo Sinh Dữ Liệu Tổng Hợp TTS (Milestone 3)

- **Thời gian thực hiện**: {time.strftime('%Y-%m-%d %H:%M:%S')}
- **Thời gian xử lý**: {elapsed:.1f} giây
- **Tổng số mẫu âm thanh**: {len(all_entries)}
- **Mẫu mới sinh**: {generated_count}
- **Mẫu bỏ qua (đã tồn tại)**: {skipped_count}
- **Mẫu lỗi**: {failed_count}

## 1. Phân bổ theo Nhãn (Label Distribution)
| Nhãn | Số lượng | Tỷ lệ |
| :--- | :--- | :--- |
| **Positive** (Chứa 'ViKa') | {stats_by_label['positive']} | {stats_by_label['positive']/max(1, len(all_entries))*100:.1f}% |
| **Negative** (Không chứa 'ViKa') | {stats_by_label['negative']} | {stats_by_label['negative']/max(1, len(all_entries))*100:.1f}% |

## 2. Phân bổ Vị trí Từ khóa (Keyword Position & Confusers)
| Nhóm dữ liệu | Vị trí / Mục đích | Số lượng |
| :--- | :--- | :--- |
| **isolated** | Từ khóa độc lập (ViKa, ViKa ơi) | {stats_by_position.get('isolated', 0)} |
| **head** | Từ khóa ở đầu câu | {stats_by_position.get('head', 0)} |
| **middle** | Từ khóa ở giữa câu | {stats_by_position.get('middle', 0)} |
| **tail** | Từ khóa ở cuối câu | {stats_by_position.get('tail', 0)} |
| **phonetic_confusers** | Từ gần âm gây nhiễu (ví da, vi ca, pizza...) | {stats_by_position.get('phonetic_confusers', 0)} |
| **conversational** | Câu thoại đời sống không chứa từ khóa | {stats_by_position.get('conversational', 0)} |

## 3. Phân bổ theo Giọng đọc (Speaker Distribution)
| Speaker ID | Giọng đọc TTS | Vùng miền / Ngôn ngữ | Số lượng |
| :--- | :--- | :--- | :--- |
"""
    for spk_id, count in sorted(stats_by_speaker.items()):
        report_content += f"| `{spk_id}` | Edge-TTS Neural | {'Bắc' if 'vn' in spk_id else 'English'} | {count} |\n"

    report_path = os.path.abspath(os.path.join(base_raw_dir, "..", "..", "artifacts", "tts_generation_report.md"))
    os.makedirs(os.path.dirname(report_path), exist_ok=True)
    with open(report_path, "w", encoding="utf-8") as rf:
        rf.write(report_content)

    print(f"[+] Báo cáo chi tiết đã lưu tại: {report_path}")


def main():
    parser = argparse.ArgumentParser(description="Sinh dữ liệu tổng hợp TTS cho ViKa KWS")
    parser.add_argument(
        "--config",
        default="vika-kws/configs/tts_prompts.yaml",
        help="Đường dẫn file cấu hình YAML câu thoại và giọng đọc",
    )
    parser.add_argument(
        "--output-dir",
        default="vika-kws/data/raw",
        help="Thư mục lưu các tệp âm thanh WAV đầu ra",
    )
    parser.add_argument(
        "--manifest",
        default="vika-kws/data/manifests/tts_manifest.csv",
        help="Đường dẫn file manifest CSV đầu ra",
    )
    parser.add_argument(
        "--limit-per-group",
        type=int,
        default=None,
        help="Giới hạn số câu mỗi nhóm (dùng để test nhanh)",
    )
    parser.add_argument(
        "--fast-mode",
        action="store_true",
        help="Chế độ nhanh: chỉ dùng rate=+0%%, pitch=+0Hz",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Chỉ kiểm tra danh sách mà không tải/ghi file",
    )

    args = parser.parse_args()
    asyncio.run(run_generation(args))


if __name__ == "__main__":
    main()
