"""
Sinh cac cau dap sau wake word ("Da", "Vang em day", ...) va nhung vao firmware.

Hai buoc:
  1. (tuy chon) --synthesize : tao wav/<id>.wav bang edge-tts (giong nu HoaiMy).
                               Can Internet: van ban duoc gui toi dich vu TTS
                               truc tuyen cua Microsoft.
  2. (luon chay)              : doc wav/<id>.wav (moi dinh dang/sample rate),
                               dua ve PCM s16 16 kHz mono, cat khoang lang, fade,
                               chuan hoa am luong, roi sinh
                               main/audio/ack_voices_data.c

Thay bang giong cua team ServerVika:
  dat file vao deployment/ack_voices/wav/ voi DUNG ten <id>.wav (xem PHRASES),
  roi chay lai script KHONG kem --synthesize. Khong can sua code firmware.

Chay (can python co edge_tts + av, vi du python cua scoop):
  python deployment/ack_voices/gen_ack_voices.py --synthesize   # lan dau
  python deployment/ack_voices/gen_ack_voices.py                # chi chuyen doi
"""
import argparse
import asyncio
import io
import sys
from pathlib import Path

import av
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
WAV_DIR = Path(__file__).resolve().parent / "wav"
OUT_C = ROOT / "main" / "audio" / "ack_voices_data.c"

SAMPLE_RATE = 16000

# id (ten file / ten bien C), van ban
PHRASES = [
    ("da", "Dạ"),
    ("vang_em_day", "Vâng em đây"),
    ("co_em", "Có em"),
    ("em_nghe", "Em nghe"),
]

# Giong nu duy nhat cua edge-tts cho tieng Viet. edge-tts khong ho tro style cam
# xuc cho vi-VN, nen "nhe nhang, dieu da" chi chinh duoc qua toc do va cao do.
DEFAULT_VOICE = "vi-VN-HoaiMyNeural"
DEFAULT_RATE = "-8%"     # cham hon chut -> mem mai
DEFAULT_PITCH = "+12Hz"  # cao hon chut -> nu tinh, tuoi tan hon

SILENCE_THRESHOLD = 0.012   # bien do (0..1) duoi muc nay coi la im lang khi cat
LEAD_PAD_MS = 15            # giu lai mot chut truoc tieng dau tien
TAIL_PAD_MS = 40            # va sau tieng cuoi (giu duoi am "a", "e")
FADE_IN_MS = 8
FADE_OUT_MS = 25
TARGET_PEAK = 0.80          # dinh sau chuan hoa (~ -2 dBFS); volume firmware nhan them


def decode_to_pcm(data: bytes) -> np.ndarray:
    """Giai ma bat ky audio nao PyAV doc duoc -> float32 mono 16 kHz trong [-1, 1]."""
    container = av.open(io.BytesIO(data))
    resampler = av.AudioResampler(format="s16", layout="mono", rate=SAMPLE_RATE)
    chunks = []
    for frame in container.decode(audio=0):
        for out in resampler.resample(frame):
            chunks.append(out.to_ndarray().reshape(-1))
    for out in resampler.resample(None):  # xa phan con lai trong resampler
        chunks.append(out.to_ndarray().reshape(-1))
    container.close()
    if not chunks:
        raise ValueError("khong giai ma duoc mau nao")
    return np.concatenate(chunks).astype(np.float32) / 32768.0


def write_wav(path: Path, pcm: np.ndarray) -> None:
    import wave

    path.parent.mkdir(parents=True, exist_ok=True)
    s16 = np.clip(np.round(pcm * 32767.0), -32768, 32767).astype("<i2")
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SAMPLE_RATE)
        w.writeframes(s16.tobytes())


async def tts_one(text: str, voice: str, rate: str, pitch: str, attempts: int = 5) -> bytes:
    """Dich vu edge-tts chap chon: thinh thoang tra NoAudioReceived ngau nhien
    voi CUNG tham so (da kiem chung). Thu lai co gian cach."""
    import edge_tts

    last = None
    for i in range(attempts):
        try:
            com = edge_tts.Communicate(text=text, voice=voice, rate=rate, pitch=pitch)
            buf = bytearray()
            async for chunk in com.stream():
                if chunk["type"] == "audio":
                    buf.extend(chunk["data"])
            if buf:
                return bytes(buf)
            last = RuntimeError("stream rong")
        except Exception as e:  # NoAudioReceived, loi mang tam thoi...
            last = e
        await asyncio.sleep(1.0 + i)
    raise RuntimeError(f"edge-tts that bai {attempts} lan cho '{text}': {last!r}")


def synthesize(force: bool, voice: str, rate: str, pitch: str) -> None:
    print(f"== Tao giong bang edge-tts: voice={voice} rate={rate} pitch={pitch}")
    for pid, text in PHRASES:
        dst = WAV_DIR / f"{pid}.wav"
        if dst.exists() and not force:
            print(f"  bo qua {dst.name} (da co; dung --force de tao lai)")
            continue
        mp3 = asyncio.run(tts_one(text, voice, rate, pitch))
        write_wav(dst, decode_to_pcm(mp3))
        print(f"  tao {dst.name}  <- '{text}'")


def clean(pcm: np.ndarray) -> np.ndarray:
    """Cat khoang lang hai dau, fade in/out, chuan hoa dinh."""
    loud = np.flatnonzero(np.abs(pcm) > SILENCE_THRESHOLD)
    if loud.size == 0:
        raise ValueError("clip toan im lang")
    start = max(0, loud[0] - LEAD_PAD_MS * SAMPLE_RATE // 1000)
    end = min(len(pcm), loud[-1] + 1 + TAIL_PAD_MS * SAMPLE_RATE // 1000)
    pcm = pcm[start:end].copy()

    fi = min(len(pcm), FADE_IN_MS * SAMPLE_RATE // 1000)
    fo = min(len(pcm), FADE_OUT_MS * SAMPLE_RATE // 1000)
    if fi:
        pcm[:fi] *= np.linspace(0.0, 1.0, fi, dtype=np.float32)
    if fo:
        pcm[-fo:] *= np.linspace(1.0, 0.0, fo, dtype=np.float32)

    peak = float(np.max(np.abs(pcm)))
    if peak > 0:
        pcm *= TARGET_PEAK / peak
    return pcm


def emit_c(clips) -> None:
    lines = [
        "/*",
        " * AUTO-GENERATED by deployment/ack_voices/gen_ack_voices.py - KHONG SUA TAY.",
        " * Cau dap sau wake word, PCM s16 16 kHz mono, nam trong flash (khong ton RAM).",
        " * Thay giong: dat WAV vao deployment/ack_voices/wav/ roi chay lai script.",
        " */",
        '#include "ack_voices.h"',
        "",
    ]
    for pid, text, s16 in clips:
        lines.append(f"/* '{text}' - {len(s16)} mau, {len(s16) / SAMPLE_RATE * 1000:.0f} ms */")
        lines.append(f"static const int16_t s_ack_{pid}[{len(s16)}] = {{")
        for i in range(0, len(s16), 16):
            lines.append("    " + ", ".join(str(int(v)) for v in s16[i:i + 16]) + ",")
        lines.append("};")
        lines.append("")
    lines.append("const ack_voice_t g_ack_voices[] = {")
    for pid, text, s16 in clips:
        lines.append(f'    {{ s_ack_{pid}, {len(s16)}, "{text}" }},')
    lines.append("};")
    lines.append("")
    lines.append("const size_t g_ack_voices_count = sizeof(g_ack_voices) / sizeof(g_ack_voices[0]);")
    lines.append("")
    OUT_C.write_text("\n".join(lines), encoding="utf-8")


def main() -> None:
    ap = argparse.ArgumentParser(description="Sinh cau dap sau wake word cho firmware.")
    ap.add_argument("--synthesize", action="store_true", help="tao WAV bang edge-tts (can Internet)")
    ap.add_argument("--force", action="store_true", help="tao lai ca WAV da co")
    ap.add_argument("--voice", default=DEFAULT_VOICE)
    ap.add_argument("--rate", default=DEFAULT_RATE)
    ap.add_argument("--pitch", default=DEFAULT_PITCH)
    args = ap.parse_args()

    if args.synthesize:
        synthesize(args.force, args.voice, args.rate, args.pitch)

    print(f"== Chuyen doi WAV trong {WAV_DIR}")
    clips = []
    missing = []
    for pid, text in PHRASES:
        src = WAV_DIR / f"{pid}.wav"
        if not src.exists():
            missing.append(src.name)
            continue
        pcm = clean(decode_to_pcm(src.read_bytes()))
        s16 = np.clip(np.round(pcm * 32767.0), -32768, 32767).astype(np.int16)
        clips.append((pid, text, s16))
        print(f"  {src.name:18} '{text}': {len(s16) / SAMPLE_RATE * 1000:5.0f} ms, "
              f"dinh {np.max(np.abs(s16))}")

    if missing:
        sys.exit(f"Thieu WAV: {', '.join(missing)}. Chay kem --synthesize hoac dat file vao {WAV_DIR}")

    emit_c(clips)
    total = sum(len(c[2]) for c in clips)
    print(f"== Da ghi {OUT_C.relative_to(ROOT)}: {len(clips)} clip, "
          f"{total * 2 / 1024:.1f} KB flash")


if __name__ == "__main__":
    main()
