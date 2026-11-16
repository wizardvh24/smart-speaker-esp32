"""
Script phân tích độ phủ dữ liệu (Data Coverage & Gap Analysis) cho ViKa KWS (Milestone 4).
Đánh giá độ cân bằng giữa giọng người thật (Bắc, Trung, Nam) và dữ liệu tổng hợp TTS,
phát hiện sớm các lỗ hổng phân bố âm học (data skew, missing accents).
"""

import os
import sys
import argparse
from typing import List, Dict, Any, Tuple

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

from vika_kws.dataset import ManifestEntry, load_manifest


def analyze_manifests(manifest_paths: List[str]) -> Dict[str, Any]:
    """Tổng hợp và phân tích độ phủ trên toàn bộ danh sách manifest."""
    all_entries: List[ManifestEntry] = []
    loaded_files = []

    for path in manifest_paths:
        abs_p = os.path.abspath(path)
        if os.path.exists(abs_p):
            entries = load_manifest(abs_p)
            all_entries.extend(entries)
            loaded_files.append((path, len(entries)))

    total_samples = len(all_entries)
    if total_samples == 0:
        return {
            "total_samples": 0,
            "loaded_files": loaded_files,
            "sources": {},
            "labels": {},
            "accents": {},
            "human_accents": {},
            "speakers": {},
            "gaps": ["Không tìm thấy mẫu dữ liệu nào trong các tệp manifest được chỉ định!"],
        }

    # Thống kê theo nguồn (Source: human vs tts)
    sources = {}
    labels = {"positive": 0, "negative": 0, "silence": 0, "noise": 0}
    accents = {}
    human_accents = {"north": 0, "central": 0, "south": 0, "unknown": 0}
    speakers = set()
    human_speakers = set()

    for e in all_entries:
        sources[e.source] = sources.get(e.source, 0) + 1
        labels[e.label] = labels.get(e.label, 0) + 1
        accents[e.accent] = accents.get(e.accent, 0) + 1
        speakers.add(e.speaker_id)

        if e.source == "human":
            human_speakers.add(e.speaker_id)
            if e.accent in human_accents:
                human_accents[e.accent] += 1
            else:
                human_accents["unknown"] += 1

    # Phân tích lỗ hổng dữ liệu (Gap Analysis)
    gaps = []
    total_human = sources.get("human", 0)

    if total_human == 0:
        gaps.append("[LỖ HỔNG LỚN] Chưa có bất kỳ mẫu giọng người thật nào trong tập dữ liệu!")
    else:
        # Kiểm tra tỷ lệ giọng người thật so với tổng thể
        human_ratio = total_human / total_samples
        if human_ratio < 0.20:
            gaps.append(
                f"[CẢNH BÁO] Tỷ lệ giọng người thật đang quá thấp ({human_ratio:.1%} < 20% tổng số mẫu). Cần bổ sung thêm người thật để tránh phụ thuộc vào TTS!"
            )

        # Kiểm tra độ phủ 3 miền Bắc - Trung - Nam trên giọng người thật
        for region in ["north", "central", "south"]:
            count = human_accents.get(region, 0)
            ratio = count / total_human
            if count == 0:
                gaps.append(
                    f"[LỖ HỔNG VÙNG MIỀN] Hoàn toàn thiếu dữ liệu giọng miền {region.upper()} ở tập người thật! Tuyệt đối không chỉ bù thêm mẫu miền khác."
                )
            elif ratio < 0.15:
                gaps.append(
                    f"[CẢNH BÁO VÙNG MIỀN] Giọng miền {region.upper()} chỉ chiếm {ratio:.1%} (< 15% tập người thật). Cần tăng cường người nói miền này."
                )

        if len(human_speakers) < 3:
            gaps.append(
                f"[CẢNH BÁO ĐA DẠNG NGƯỜI NÓI] Hiện chỉ có {len(human_speakers)} người nói thật. Khuyến nghị tối thiểu 5 - 10 người để tránh overfit."
            )

    # Kiểm tra tỷ lệ cân bằng nhãn
    pos_ratio = labels.get("positive", 0) / max(1, total_samples)
    if pos_ratio < 0.20:
        gaps.append(f"[CẢNH BÁO NHÃN] Tỷ lệ mẫu positive đang quá thấp ({pos_ratio:.1%} < 20%).")
    elif pos_ratio > 0.50:
        gaps.append(f"[CẢNH BÁO NHÃN] Tỷ lệ mẫu positive đang quá cao ({pos_ratio:.1%} > 50%). Mô hình có thể dễ bị kích hoạt nhầm.")

    return {
        "total_samples": total_samples,
        "loaded_files": loaded_files,
        "sources": sources,
        "labels": labels,
        "accents": accents,
        "human_accents": human_accents,
        "speakers_count": len(speakers),
        "human_speakers_count": len(human_speakers),
        "gaps": gaps,
    }


def generate_report_markdown(stats: Dict[str, Any]) -> str:
    """Tạo báo cáo chi tiết dưới định dạng Markdown."""
    total = stats["total_samples"]
    md = f"""# Báo Cáo Phân Tích Độ Phủ Dữ Liệu (Data Coverage Report)

- **Tổng số mẫu âm thanh**: {total} mẫu
- **Tổng số người nói (Speakers)**: {stats.get('speakers_count', 0)} (Người thật: {stats.get('human_speakers_count', 0)})
- **Tệp Manifest nguồn**:
"""
    for fname, count in stats.get("loaded_files", []):
        md += f"  * `{fname}`: {count} mẫu\n"

    md += f"""
## 1. Phân bổ Nguồn dữ liệu (Source Distribution)
| Nguồn | Số lượng | Tỷ lệ |
| :--- | :--- | :--- |
"""
    for src, count in sorted(stats.get("sources", {}).items()):
        md += f"| `{src}` | {count} | {count/max(1, total)*100:.1f}% |\n"

    md += f"""
## 2. Phân bổ Nhãn (Label Distribution)
| Nhãn | Số lượng | Tỷ lệ |
| :--- | :--- | :--- |
"""
    for lbl, count in sorted(stats.get("labels", {}).items()):
        if count > 0:
            md += f"| **{lbl}** | {count} | {count/max(1, total)*100:.1f}% |\n"

    md += f"""
## 3. Phân bổ Vùng miền Giọng Người thật (Human Accent Breakdown)
| Vùng miền | Số mẫu người thật | Tỷ lệ trong tập Human |
| :--- | :--- | :--- |
"""
    total_human = stats.get("sources", {}).get("human", 0)
    for acc in ["north", "central", "south", "unknown"]:
        c = stats.get("human_accents", {}).get(acc, 0)
        md += f"| **Miền {acc.capitalize()}** | {c} | {c/max(1, total_human)*100:.1f}% |\n"

    md += "\n## 4. Phân tích Lỗ hổng & Đánh giá Rủi ro (Gap Analysis)\n"
    gaps = stats.get("gaps", [])
    if not gaps:
        md += "> [!NOTE]\n> **Tập dữ liệu đạt chuẩn cân bằng rất tốt!** Đủ tỷ lệ 3 miền Bắc - Trung - Nam và tỷ lệ nhãn hài hòa.\n"
    else:
        for g in gaps:
            md += f"- ⚠️ {g}\n"

    return md


def main():
    parser = argparse.ArgumentParser(description="Phân tích độ phủ và phát hiện thiếu hụt dữ liệu KWS")
    parser.add_argument(
        "--manifests",
        nargs="+",
        default=[
            "vika-kws/data/manifests/tts_manifest.csv",
            "vika-kws/data/manifests/human_manifest.csv",
        ],
        help="Danh sách các file manifest cần phân tích",
    )
    parser.add_argument(
        "--output-report",
        default="vika-kws/artifacts/data_coverage_report.md",
        help="Đường dẫn lưu file báo cáo Markdown",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Thoát với mã lỗi 1 nếu phát hiện lỗ hổng nghiêm trọng",
    )

    args = parser.parse_args()

    stats = analyze_manifests(args.manifests)

    print("\n" + "=" * 65)
    print("      VIKA KWS — PHÂN TÍCH ĐỘ PHỦ DỮ LIỆU & LỖ HỔNG ÂM HỌC")
    print("=" * 65)
    print(f"Tổng số mẫu: {stats['total_samples']}")
    print(f"Nguồn: {stats['sources']}")
    print(f"Nhãn: {stats['labels']}")
    print(f"Giọng người thật: {stats['human_accents']}")

    print("\n[!] KẾT QUẢ PHÂN TÍCH LỖ HỔNG (GAP ANALYSIS):")
    if not stats["gaps"]:
        print("  [+] Không phát hiện lỗ hổng lớn! Dữ liệu cân bằng tốt.")
    else:
        for g in stats["gaps"]:
            print(f"  * {g}")

    report_md = generate_report_markdown(stats)
    out_rep_path = os.path.abspath(args.output_report)
    os.makedirs(os.path.dirname(out_rep_path), exist_ok=True)
    with open(out_rep_path, "w", encoding="utf-8") as f:
        f.write(report_md)

    print(f"\n[+] Báo cáo Markdown chi tiết đã lưu: {out_rep_path}")
    print("=" * 65 + "\n")

    if args.strict and any("[LỖ HỔNG LỚN]" in g for g in stats["gaps"]):
        sys.exit(1)


if __name__ == "__main__":
    main()
