import tensorflow as tf

interp = tf.lite.Interpreter(model_path='deployment/converted/weakword_clip_float32.tflite')
interp.allocate_tensors()
for i, op in enumerate(interp._get_ops_details()):
    print(f"Op {i:2d}: {op['op_name']:20s} inputs={op['inputs']} outputs={op['outputs']}")

for t in interp.get_tensor_details():
    if len(t['shape']) > 0:
        print(f"Tensor {t['index']:2d}: {t['name']:40s} shape={t['shape']}")

