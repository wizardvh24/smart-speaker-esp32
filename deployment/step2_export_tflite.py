"""
BƯỚC 2: Export stream_model sang TFLite INT8 (Full Integer Quantization).
Chạy:
  C:/Espressif/tools/python/v6.0/venv/Scripts/python.exe deployment/step2_export_tflite.py
Output:
  deployment/vika_kws_stream_int8.tflite
"""
import os
import sys
import json
from pathlib import Path
import h5py
import numpy as np
import tensorflow as tf

PROJECT_ROOT = Path(__file__).resolve().parent.parent
os.chdir(PROJECT_ROOT)

def build_stream_model(config):
    m = config['audio']['mel_bins']
    stem_f = config['model']['stem_filters']
    blocks_f = config['model']['block_filters']
    dilations = config['model']['dilations']
    width = (m - 3) // 2 + 1

    stem_layer = tf.keras.layers.Conv2D(stem_f, (3, 3), strides=(1, 2), padding='valid', use_bias=False, name='stem')
    stem_bn = tf.keras.layers.BatchNormalization(name='stem_bn')
    stem_relu = tf.keras.layers.ReLU(name='stem_relu')

    dw_stream_layers = []
    pw_layers = []
    bn_layers = []
    relu_layers = []

    for i, (ch, d) in enumerate(zip(blocks_f, dilations)):
        dw_stream_layers.append(tf.keras.layers.DepthwiseConv2D((3, 1), padding='valid', use_bias=False, name=f'dw_stream_{i}'))
        pw_layers.append(tf.keras.layers.Conv2D(ch, 1, use_bias=False, name=f'pw_{i}'))
        bn_layers.append(tf.keras.layers.BatchNormalization(name=f'bn_{i}'))
        relu_layers.append(tf.keras.layers.ReLU(name=f'relu_{i}'))

    head_dense = tf.keras.layers.Dense(1, activation='sigmoid', name='probability')

    # Model IO
    frame_inp = tf.keras.Input((1, m, 1), name='frame')
    state_stem_inp = tf.keras.Input((2, m, 1), name='state_stem')
    states_inp = [state_stem_inp]

    x = tf.keras.layers.Concatenate(axis=1)([state_stem_inp, frame_inp])
    next_states = [tf.keras.layers.Lambda(lambda t: t[:, 1:, :, :], name='next_stem')(x)]
    x = stem_relu(stem_bn(stem_layer(x)))

    in_ch = stem_f
    for i, (out_ch, d) in enumerate(zip(blocks_f, dilations)):
        st_inp = tf.keras.Input((2 * d, width, in_ch), name=f'state_{i}')
        states_inp.append(st_inp)
        stacked = tf.keras.layers.Concatenate(axis=1)([st_inp, x])
        next_states.append(tf.keras.layers.Lambda(lambda t: t[:, 1:, :, :], name=f'next_state_{i}')(stacked))
        spaced = tf.keras.layers.Lambda(
            lambda t, dil=d: tf.concat([t[:, 0:1, :, :], t[:, dil:dil + 1, :, :], t[:, 2 * dil:2 * dil + 1, :, :]], axis=1),
            name=f'spaced_{i}'
        )(stacked)
        x = relu_layers[i](bn_layers[i](pw_layers[i](dw_stream_layers[i](spaced))))
        in_ch = out_ch

    gap = tf.keras.layers.GlobalAveragePooling2D(name='frequency_mean')(x)
    prob_out = head_dense(gap)

    stream_model = tf.keras.Model([frame_inp] + states_inp, [prob_out] + next_states, name='vika_stream')

    # Load weights
    f = h5py.File('model/run_001/best.weights.h5', 'r')
    stem_layer.set_weights([np.array(f['layers/conv2d/vars/0'])])
    stem_bn.set_weights([np.array(f[f'layers/batch_normalization/vars/{k}']) for k in range(4)])

    for i in range(len(blocks_f)):
        dw_key = 'depthwise_conv2d' if i == 0 else f'depthwise_conv2d_{i}'
        pw_key = f'conv2d_{i+1}'
        bn_key = f'batch_normalization_{i+1}'
        dw_stream_layers[i].set_weights([np.array(f[f'layers/{dw_key}/vars/0'])])
        pw_layers[i].set_weights([np.array(f[f'layers/{pw_key}/vars/0'])])
        bn_layers[i].set_weights([np.array(f[f'layers/{bn_key}/vars/{k}']) for k in range(4)])

    head_dense.set_weights([np.array(f['layers/dense/vars/0']), np.array(f['layers/dense/vars/1'])])

    return stream_model

def get_rep_dataset_generator():
    calib_root = Path('esp32s3_vika_calibration_20261106')
    files = [calib_root / 'representative' / 'boundary.npz'] + sorted((calib_root / 'representative').glob('[0-9]*.npz'))
    print(f"Calibration NPZ samples: {len(files)}")

    def gen():
        for path in files:
            with np.load(path, allow_pickle=False) as data:
                # TFLite input order: state_0, state_3, state_stem, state_4, state_2, state_1, frame
                yield [
                    data['state_0'].astype(np.float32),
                    data['state_3'].astype(np.float32),
                    data['state_stem'].astype(np.float32),
                    data['state_4'].astype(np.float32),
                    data['state_2'].astype(np.float32),
                    data['state_1'].astype(np.float32),
                    data['frame'].astype(np.float32),
                ]
    return gen

def main():
    print("==================================================")
    print(" BƯỚC 2: EXPORT STREAM_MODEL SANG TFLITE INT8")
    print("==================================================")
    with open('model/run_001/config.json', 'r', encoding='utf-8') as f:
        config = json.load(f)

    stream_model = build_stream_model(config)
    print(f"Stream model parameters: {stream_model.count_params()}")

    converter = tf.lite.TFLiteConverter.from_keras_model(stream_model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    converter.representative_dataset = get_rep_dataset_generator()
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8

    print("Converting model with full INT8 PTQ across all 129 representative samples...")
    tflite_model = converter.convert()

    out_path = Path('deployment/vika_kws_stream_int8.tflite')
    out_path.parent.mkdir(exist_ok=True)
    out_path.write_bytes(tflite_model)

    size_kb = len(tflite_model) / 1024.0
    print(f"\n[+] TFLite INT8 exported successfully: {out_path}")
    print(f"    File size: {len(tflite_model)} bytes ({size_kb:.2f} KB)")
    print(f"    Config limit: {config['model']['max_int8_bytes'] / 1024.0} KB")
    assert size_kb <= config['model']['max_int8_bytes'] / 1024.0, "Model exceeds max_int8_bytes limit!"

    # Verify interpreter can load and inspect tensors
    interpreter = tf.lite.Interpreter(model_content=tflite_model)
    interpreter.allocate_tensors()
    input_details = interpreter.get_input_details()
    output_details = interpreter.get_output_details()

    print("\n--- Input Details ---")
    for item in input_details:
        scale, zp = item['quantization']
        print(f"  Input: {item['name']}, shape: {item['shape']}, dtype: {item['dtype'].__name__}, scale: {scale:.6f}, zp: {zp}")

    print("\n--- Output Details ---")
    for item in output_details:
        scale, zp = item['quantization']
        print(f"  Output: {item['name']}, shape: {item['shape']}, dtype: {item['dtype'].__name__}, scale: {scale:.6f}, zp: {zp}")

    print("==================================================")

if __name__ == '__main__':
    main()
