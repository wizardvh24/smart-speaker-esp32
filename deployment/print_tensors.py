import tensorflow as tf

interp = tf.lite.Interpreter('deployment/vika_kws_stream_int8.tflite')
interp.allocate_tensors()

print("--- INPUT DETAILS ---")
for i, t in enumerate(interp.get_input_details()):
    print(f"IN {i}: idx={t['index']} name={t['name']:35s} shape={str(t['shape']):18s} bytes={t['shape'].prod()} zp={t['quantization'][1]}")

print("\n--- OUTPUT DETAILS ---")
for i, t in enumerate(interp.get_output_details()):
    print(f"OUT {i}: idx={t['index']} name={t['name']:35s} shape={str(t['shape']):18s} bytes={t['shape'].prod()} zp={t['quantization'][1]}")

