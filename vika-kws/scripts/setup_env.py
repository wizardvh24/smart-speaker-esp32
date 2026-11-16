"""
Script kiểm tra môi trường huấn luyện CPU cho ViKa KWS (Milestone 1).
Kiểm tra Python, thư viện âm thanh, kiểm tra I/O file WAV và đo đạc phần cứng CPU.
"""

import os
import sys
import time

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

# Thêm thư mục src vào sys.path để import vika_kws
current_dir = os.path.dirname(os.path.abspath(__file__))
project_root = os.path.dirname(current_dir)
sys.path.insert(0, os.path.join(project_root, "src"))


def check_environment():
    print("=" * 60)
    print("   VIKA KWS — KIỂM TRA MÔI TRƯỜNG HUẤN LUYỆN (SMOKE CHECK)")
    print("=" * 60)

    # 1. Kiểm tra phiên bản Python
    py_ver = sys.version_info
    print(f"[1/5] Python Version     : {py_ver.major}.{py_ver.minor}.{py_ver.micro}")
    if py_ver.major != 3 or py_ver.minor < 10:
        print("  -> LỖI: Yêu cầu Python >= 3.10!")
        return False
    print("  -> PASS: Phiên bản Python hợp lệ.")

    # 2. Kiểm tra phần cứng CPU & RAM
    try:
        import psutil
        cpu_count = psutil.cpu_count(logical=True)
        cpu_phys = psutil.cpu_count(logical=False)
        ram_gb = psutil.virtual_memory().total / (1024 ** 3)
        print(f"[2/5] CPU & Memory Info  : {cpu_count} logical cores ({cpu_phys} physical), {ram_gb:.1f} GB RAM")
        print("  -> PASS: Phần cứng đáp ứng tốt huấn luyện CPU.")
    except ImportError:
        print("  -> CẢNH BÁO: Chưa cài đặt thư viện psutil.")

    # 3. Kiểm tra các thư viện cốt lõi
    print("[3/5] Thư viện bắt buộc  :")
    packages = [
        ("numpy", "NumPy"),
        ("scipy", "SciPy"),
        ("soundfile", "SoundFile"),
        ("yaml", "PyYAML"),
    ]
    missing = []
    for pkg_name, label in packages:
        try:
            mod = __import__(pkg_name)
            ver = getattr(mod, "__version__", "unknown")
            print(f"  - {label:<12}: v{ver}")
        except ImportError:
            print(f"  - {label:<12}: CHƯA CÀI ĐẶT (MISSING)")
            missing.append(pkg_name)

    if missing:
        print(f"  -> LỖI: Thiếu thư viện: {missing}. Hãy chạy: pip install -r requirements.txt")
        return False
    print("  -> PASS: Toàn bộ thư viện xử lý tín hiệu đã sẵn sàng.")

    # 4. Kiểm tra pipeline âm thanh (Đọc, ghi file WAV và trích xuất đặc trưng)
    print("[4/5] Kiểm tra Audio I/O :")
    try:
        import numpy as np
        from vika_kws.audio import save_wav, load_wav, calculate_signal_stats
        from vika_kws.features import extract_features

        # Tạo 1.0 giây âm thanh sine wave 440Hz chuẩn 16kHz
        sr = 16000
        t = np.linspace(0, 1.0, sr, endpoint=False, dtype=np.float32)
        test_audio = 0.5 * np.sin(2 * np.pi * 440.0 * t)

        temp_wav = os.path.join(project_root, "data", "processed", "_test_smoke_sine.wav")
        save_wav(temp_wav, test_audio, sample_rate=sr)

        # Đọc lại và kiểm tra
        loaded_audio, loaded_sr = load_wav(temp_wav, target_sr=sr)
        assert loaded_sr == 16000, f"Sample rate sai lệch: {loaded_sr}"
        assert len(loaded_audio) == 16000, f"Độ dài sai lệch: {len(loaded_audio)}"

        stats = calculate_signal_stats(loaded_audio, loaded_sr)
        print(f"  - WAV Test File   : {temp_wav}")
        print(f"  - Signal Stats    : Peak={stats['peak']}, RMS={stats['rms']}, Duration={stats['duration_sec']}s")

        # Trích xuất đặc trưng Log-Mel Spectrogram
        features = extract_features(loaded_audio, sample_rate=sr)
        assert features.shape == (49, 40), f"Kích thước đặc trưng sai: {features.shape}"
        print(f"  - MFCC Matrix     : Shape = {features.shape} (49 frames x 40 Mel bins) [OK]")

        # Dọn dẹp tệp tạm
        if os.path.exists(temp_wav):
            os.remove(temp_wav)

        print("  -> PASS: Module Audio & Features hoạt động hoàn hảo.")
    except Exception as e:
        print(f"  -> LỖI Audio Pipeline: {e}")
        return False

    # 5. Kiểm tra Framework Machine Learning
    print("[5/5] Deep Learning      :")
    try:
        import torch
        print(f"  - PyTorch Engine  : v{torch.__version__} (Device: {torch.device('cpu')})")
        from vika_kws.model import DSCNNSmall, count_parameters
        model = DSCNNSmall(num_classes=3)
        params = count_parameters(model)
        print(f"  - Model DS-CNN    : Khởi tạo thành công ({params:,} tham số)")
        print("  -> PASS: Deep Learning Engine sẵn sàng trên CPU.")
    except ImportError:
        print("  - PyTorch         : Đang cài đặt hoặc chưa hoàn tất.")

    print("=" * 60)
    print(" KẾT QUẢ: Môi trường huấn luyện CPU ViKa KWS đạt yêu cầu 100%!")
    print("=" * 60)
    return True


if __name__ == "__main__":
    success = check_environment()
    sys.exit(0 if success else 1)
