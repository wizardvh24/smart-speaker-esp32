import asyncio
import json
import math
import os
import struct
import sys
import time
import wave
import websockets

# Ensure UTF-8 output on Windows
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

SERVER_URI = "ws://localhost:8765"
OUTPUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sessions")
os.makedirs(OUTPUT_DIR, exist_ok=True)

async def test_audio_downlink():
    print("==================================================")
    print("   MILESTONE 12: AUDIO DOWNLINK VERIFICATION TEST")
    print(f"   Connecting to Server: {SERVER_URI}...")
    print("==================================================")

    try:
        async with websockets.connect(SERVER_URI, max_size=10 * 1024 * 1024) as ws:
            print("Connected to WebSocket Server successfully.")

            # 1. Handshake: session_start
            session_payload = {
                "type": "session_start",
                "device_id": "esp32-m12-test",
                "sample_rate": 16000,
                "channels": 1,
                "format": "pcm_s16le"
            }
            await ws.send(json.dumps(session_payload))
            print("TX session_start sent. Waiting for session_ack...")

            ack = await ws.recv()
            print(f"RX ack: {ack}")

            # 2. Trigger test audio downlink
            trigger_payload = {
                "type": "trigger_downlink",
                "text": "Kiểm tra truyền dữ liệu âm thanh từ máy tính tới ESP32 thành công."
            }
            print(f"TX trigger_downlink: \"{trigger_payload['text']}\"")
            await ws.send(json.dumps(trigger_payload, ensure_ascii=False))

            received_pcm = bytearray()
            downlink_info = None
            total_frames = 0
            start_stream_time = None
            frame_times = []
            rms_list = []

            print("\nWaiting for audio downlink stream...")

            while True:
                msg = await ws.recv()

                if isinstance(msg, str):
                    data = json.loads(msg)
                    msg_type = data.get("type")

                    if msg_type == "audio_downlink_start":
                        downlink_info = data
                        start_stream_time = time.time()
                        print("\n>>> RX audio_downlink_start:")
                        print(f"    Sample Rate : {data.get('sample_rate')} Hz")
                        print(f"    Channels    : {data.get('channels')}")
                        print(f"    Total Bytes : {data.get('total_bytes')} bytes")
                        print(f"    Total Frames: {data.get('total_frames')} frames")
                        print(f"    Duration    : {data.get('duration_sec')} sec")
                        print("    Streaming binary frames started...")

                    elif msg_type == "audio_downlink_end":
                        end_stream_time = time.time()
                        total_elapsed = end_stream_time - (start_stream_time or end_stream_time)
                        print("\n>>> RX audio_downlink_end:")
                        print(f"    Frames Sent by Server: {data.get('total_frames_sent')}")
                        print(f"    Bytes Sent by Server : {data.get('total_bytes_sent')}")
                        print(f"    Server Elapsed       : {data.get('elapsed_sec')}s")
                        print(f"    Server Throughput    : {data.get('throughput_kbps')} KB/s")
                        break
                    else:
                        print(f"RX other text: {msg}")

                elif isinstance(msg, bytes):
                    frame_len = len(msg)
                    now = time.time()
                    frame_times.append(now)
                    total_frames += 1
                    received_pcm.extend(msg)

                    # Compute RMS
                    num_samples = frame_len // 2
                    if num_samples > 0:
                        samples = struct.unpack(f"<{num_samples}h", msg)
                        rms = math.sqrt(sum(s * s for s in samples) / num_samples)
                        rms_list.append(rms)

                    if total_frames % 25 == 0:
                        print(f"    Received frame #{total_frames}: {frame_len} bytes (Total {len(received_pcm)} bytes, RMS: {rms:.1f})")

            # 3. Analyze Results
            expected_bytes = downlink_info.get("total_bytes", 0) if downlink_info else 0
            expected_frames = downlink_info.get("total_frames", 0) if downlink_info else 0
            actual_bytes = len(received_pcm)

            print("\n==================================================")
            print("   VERIFICATION & INTEGRITY REPORT (MILESTONE 12)")
            print("==================================================")
            print(f"Total Frames Received : {total_frames} / {expected_frames}")
            print(f"Total Bytes Received  : {actual_bytes} / {expected_bytes} bytes")

            bytes_match = (actual_bytes == expected_bytes)
            frames_match = (total_frames == expected_frames)

            print(f"Packet Loss Rate      : {0.0 if frames_match else (expected_frames - total_frames)}%")
            print(f"Data Completeness     : {100.0 * actual_bytes / max(expected_bytes, 1):.2f}%")

            avg_rms = sum(rms_list) / len(rms_list) if rms_list else 0
            print(f"Average Audio RMS     : {avg_rms:.1f}")

            # Inter-frame arrival delta
            if len(frame_times) > 1:
                deltas = [frame_times[i] - frame_times[i-1] for i in range(1, len(frame_times))]
                avg_delta_ms = (sum(deltas) / len(deltas)) * 1000
                print(f"Average Frame Delta   : {avg_delta_ms:.1f} ms (Target: ~20.0 ms)")

            # Save received PCM to WAV file
            out_wav_path = os.path.join(OUTPUT_DIR, "verify_m12_downlink_received.wav")
            with wave.open(out_wav_path, "wb") as wf:
                wf.setnchannels(1)
                wf.setsampwidth(2)
                wf.setframerate(16000)
                wf.writeframes(received_pcm)

            print(f"Saved Received WAV    : {out_wav_path}")
            print(f"WAV Audio Duration    : {actual_bytes / (16000 * 2):.2f} seconds")

            if bytes_match and frames_match and avg_rms > 30.0:
                print("\n>>> MILESTONE 12 VERIFICATION RESULT: PASSED (SUCCESS) <<<")
                print("All binary audio frames delivered with 100% integrity, zero packet loss,")
                print("and verified speech energy! Ready for MAX98357A I2S TX playback in Milestone 13.")
                return True
            else:
                print("\n>>> MILESTONE 12 VERIFICATION RESULT: FAILED <<<")
                return False

    except Exception as e:
        print(f"Connection or test error: {e}")
        return False

if __name__ == "__main__":
    success = asyncio.run(test_audio_downlink())
    sys.exit(0 if success else 1)
