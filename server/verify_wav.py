import glob
import math
import os
import struct
import sys
import wave

# Đảm bảo mã hóa UTF-8 trên Windows console
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

# Winsound có sẵn trên Windows Python standard library
try:
    import winsound
    HAS_WINSOUND = True
except ImportError:
    HAS_WINSOUND = False

SESSIONS_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sessions")

def analyze_wav(file_path):
    with wave.open(file_path, "rb") as wf:
        channels = wf.getnchannels()
        sampwidth = wf.getsampwidth()
        framerate = wf.getframerate()
        nframes = wf.getnframes()
        duration = nframes / framerate

        raw_data = wf.readframes(nframes)
        samples = struct.unpack(f"<{nframes}h", raw_data) if sampwidth == 2 else []

    if not samples:
        return None

    peak = max(abs(s) for s in samples)
    peak_pct = (peak / 32767.0) * 100
    rms = math.sqrt(sum(s * s for s in samples) / len(samples))
    dc_offset = sum(samples) / len(samples)

    # Đếm mẫu bị méo clipping (gần ngưỡng 32700)
    clipping_count = sum(1 for s in samples if abs(s) >= 32700)
    clipping_pct = (clipping_count / len(samples)) * 100

    # Ước lượng mức sàn nhiễu và dải động
    sorted_samples = sorted(abs(s) for s in samples)
    noise_floor_sample = sorted_samples[int(len(sorted_samples) * 0.1)]
    snr_est_db = 20 * math.log10(peak / (noise_floor_sample + 1)) if noise_floor_sample > 0 else 0

    return {
        "file": os.path.basename(file_path),
        "path": file_path,
        "duration": duration,
        "framerate": framerate,
        "channels": channels,
        "bits": sampwidth * 8,
        "total_samples": len(samples),
        "peak": peak,
        "peak_pct": peak_pct,
        "rms": rms,
        "dc_offset": dc_offset,
        "clipping_count": clipping_count,
        "clipping_pct": clipping_pct,
        "noise_floor": noise_floor_sample,
        "snr_db": snr_est_db,
    }

def print_report(res):
    print("=" * 60)
    print(f"BAO CAO PHAN TICH CHAT LUONG AM THANH: {res['file']}")
    print("=" * 60)
    print(f"Thoi luong         : {res['duration']:.2f} giay")
    print(f"Tan so lay mau     : {res['framerate']} Hz (Chuan STT: 16000 Hz) -> {'[DAT]' if res['framerate'] == 16000 else '[SAI]'}")
    print(f"So kenh            : {res['channels']} kenh (Chuan STT: Mono 1 kenh) -> {'[DAT]' if res['channels'] == 1 else '[SAI]'}")
    print(f"Do sau bit         : {res['bits']}-bit Signed PCM -> {'[DAT]' if res['bits'] == 16 else '[SAI]'}")
    print(f"Bien do dinh (Peak): {res['peak']} / 32767 ({res['peak_pct']:.1f}%)")
    print(f"Nang luong RMS     : {res['rms']:.1f}")
    print(f"Do lech DC (Offset): {res['dc_offset']:.1f} (Ly tuong ~ 0)")
    print(f"Meo Clipping       : {res['clipping_count']} mau ({res['clipping_pct']:.2f}%) -> {'[TOT - Khong meo]' if res['clipping_count'] == 0 else '[CANH BAO - Bi vo tieng]'}")
    print(f"Uoc luong SNR      : {res['snr_db']:.1f} dB")
    print("-" * 60)

    # Đánh giá tổng quan
    issues = []
    if res['framerate'] != 16000:
        issues.append("Tan so khong phai 16kHz")
    if res['channels'] != 1:
        issues.append("Can la 1 kenh Mono")
    if res['peak'] < 300:
        issues.append("Am luong qua nho (Gan nhu im lang)")
    if res['clipping_count'] > 10:
        issues.append("Tin hieu bi vo bien do (Qua to hoac meo gain)")

    if not issues:
        print("KET LUAN KY THUAT   : Am thanh dat chuan chat luong tin hieu so!")
        print("DANH GIA TAI NGHE   : Hay mo file WAV de nghe kiem tra giong noi that.")
    else:
        print("CANH BAO PHAT HIEN : " + ", ".join(issues))
    print("=" * 60)

def main():
    wav_files = sorted(glob.glob(os.path.join(SESSIONS_DIR, "*.wav")))
    if not wav_files:
        print(f"Chua tim thay file WAV nao trong thu muc: {SESSIONS_DIR}")
        return

    # Lấy file mới nhất
    latest_file = wav_files[-1]
    res = analyze_wav(latest_file)
    if res:
        print_report(res)

    # Phát âm thanh thử nếu có argument --play hoặc -p
    if ("--play" in sys.argv or "-p" in sys.argv) and HAS_WINSOUND:
        print(f"\nDang phat am thanh file: {res['file']} qua loa PC...")
        winsound.PlaySound(latest_file, winsound.SND_FILENAME)
        print("Phat xong.")
    elif HAS_WINSOUND:
        print(f"\nMeo: Chay 'python verify_wav.py --play' de phat truc tiep file qua loa PC!")

if __name__ == "__main__":
    main()
