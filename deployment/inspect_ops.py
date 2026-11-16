import tensorflow as tf

interp = tf.lite.Interpreter('deployment/vika_kws_stream_int8.tflite')
interp.allocate_tensors()
ops = interp._get_ops_details()
tensor_details = interp.get_tensor_details()
tensor_map = {t['index']: t for t in tensor_details}

print(f"Total ops: {len(ops)}")
for i, op in enumerate(ops):
    in_names = [tensor_map[idx]['name'] for idx in op['inputs']]
    out_names = [tensor_map[idx]['name'] for idx in op['outputs']]
    print(f"Op {i:2d}: {op['op_name']:15s} in_idx={op['inputs']} out_idx={op['outputs']}")
    print(f"       in:  {in_names}")
    print(f"       out: {out_names}")

