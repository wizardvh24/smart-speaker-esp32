"""
BƯỚC 4: Chuyển một file .tflite sang C header byte array cho component vika_kws_v2.

Lưu ý: KHÔNG ghi ra components/vika_kws_v2/src/vika_model_data.h — file đó là
selector viết tay, dùng CONFIG_VIKA_V2_MODEL_* để chọn một trong các header sinh
ra bởi script này.

Chạy (sinh cả hai model):
  PY=C:/Espressif/tools/python/v6.0/venv/Scripts/python.exe
  $PY deployment/step4_gen_header.py \
      --src deployment/vika_kws_stream_int8.tflite \
      --out components/vika_kws_v2/src/vika_model_data_legacy.h
  $PY deployment/step4_gen_header.py \
      --src deployment/vika_stream_int8.tflite \
      --out components/vika_kws_v2/src/vika_model_data_stream.h
"""
import argparse
from pathlib import Path

DEFAULT_SRC = 'deployment/vika_kws_stream_int8.tflite'
DEFAULT_OUT = 'components/vika_kws_v2/src/vika_model_data_legacy.h'
FORBIDDEN_OUT = 'vika_model_data.h'


def generate(src: Path, dst: Path) -> int:
    assert src.exists(), f"Source tflite file not found: {src}"
    assert dst.name != FORBIDDEN_OUT, (
        f"{FORBIDDEN_OUT} is the hand-written selector header; "
        "pick vika_model_data_legacy.h / vika_model_data_stream.h instead."
    )

    dst.parent.mkdir(parents=True, exist_ok=True)

    data = src.read_bytes()
    size = len(data)

    lines = [
        '/* AUTO-GENERATED — DO NOT EDIT MANUALLY */',
        f'/* Generated from: {src} */',
        f'/* Size: {size} bytes ({size / 1024.0:.2f} KB) */',
        '/* Generator: deployment/step4_gen_header.py */',
        '#pragma once',
        '#include <stddef.h>',
        '#include <stdint.h>',
        '',
        f'#define VIKA_MODEL_DATA_SIZE {size}u',
        '',
        '__attribute__((aligned(16)))',
        f'static const unsigned char g_vika_model_data[{size}] = {{',
    ]

    for i in range(0, size, 12):
        chunk = data[i:i + 12]
        hex_str = ', '.join(f'0x{b:02x}' for b in chunk)
        lines.append(f'    {hex_str},')

    lines += ['};', '']
    dst.write_text('\n'.join(lines), encoding='utf-8')
    return size


def main() -> None:
    parser = argparse.ArgumentParser(
        description='Convert a .tflite file into a C byte-array header for vika_kws_v2.')
    parser.add_argument('--src', default=DEFAULT_SRC, help=f'Input .tflite (default: {DEFAULT_SRC})')
    parser.add_argument('--out', default=DEFAULT_OUT, help=f'Output C header (default: {DEFAULT_OUT})')
    args = parser.parse_args()

    src = Path(args.src)
    dst = Path(args.out)
    size = generate(src, dst)

    print(f"[+] C header successfully generated: {dst}")
    print(f"    Source: {src}")
    print(f"    Size: {size} bytes ({size / 1024.0:.2f} KB)")
    print(f"    Aligned: 16 bytes for ESP32 vector acceleration")


if __name__ == '__main__':
    main()
