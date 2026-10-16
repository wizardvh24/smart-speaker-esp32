import asyncio
import json
import logging
import math
import os
import struct
import sys
import time
import wave
from datetime import datetime
import numpy as np

# Đảm bảo xuất UTF-8 chuẩn trên Windows console
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

# Milestone 9: STT Engine độc lập
from stt.stt_engine import transcribe, get_stt_engine

# Milestone 10: LLM Engine độc lập
from llm.llm_engine import generate_response, get_llm_engine

# Milestone 11: TTS Engine độc lập
from tts.tts_engine import synthesize, get_tts_engine

# Cấu hình format log chuẩn theo yêu cầu dự án
logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(message)s",
    datefmt="%H:%M:%S",
)
logger = logging.getLogger("WS_SERVER")

HOST = "0.0.0.0"
PORT = 8765

# Thư mục lưu file WAV (Milestone 7 & 8)
SESSIONS_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sessions")
os.makedirs(SESSIONS_DIR, exist_ok=True)

def save_pcm_to_wav(pcm_bytes, sample_rate=16000, channels=1):
    """Lưu mảng byte PCM Signed 16-bit Mono thành file WAV chuẩn"""
    if not pcm_bytes:
        logger.warning("No PCM data to save.")
        return None

    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    wav_filename = f"session_{timestamp}.wav"
    wav_path = os.path.join(SESSIONS_DIR, wav_filename)

    with wave.open(wav_path, "wb") as wf:
        wf.setnchannels(channels)
        wf.setsampwidth(2)  # 16-bit = 2 bytes
        wf.setframerate(sample_rate)
        wf.writeframes(pcm_bytes)

    # Phân tích thông số âm thanh
    sample_count = len(pcm_bytes) // 2
    duration_sec = sample_count / sample_rate

    # Đọc lại samples để tính Peak và RMS
    samples = struct.unpack(f"<{sample_count}h", pcm_bytes)
    peak = max((abs(s) for s in samples), default=0)
    rms = math.sqrt(sum(s * s for s in samples) / sample_count) if sample_count > 0 else 0

    logger.info("==================================================")
    logger.info("   [MILESTONE 7] AUDIO SESSION COMPLETED & SAVED")
    logger.info("==================================================")
    logger.info(f"File Saved   : sessions/{wav_filename}")
    logger.info(f"Full Path    : {wav_path}")
    logger.info(f"Total Samples: {sample_count}")
    logger.info(f"Duration     : {duration_sec:.2f} seconds")
    logger.info(f"Audio Format : {sample_rate} Hz, {channels} channel(s), PCM 16-bit")
    logger.info(f"Signal Stats : Peak = {peak} / 32767, RMS = {rms:.1f}")
    if peak < 300:
        logger.warning("CẢNH BÁO: Âm lượng file thu được rất nhỏ! Hãy nói to hoặc gần mic hơn.")
    else:
        logger.info("Tín hiệu tốt! Mở file WAV trên để nghe kiểm tra giọng nói (Milestone 8).")
    logger.info("==================================================")

    return wav_path

async def stream_audio_downlink(websocket, pcm_data: bytes, sample_rate: int = 16000, channels: int = 1):
    """
    Milestone 12: Stream luồng âm thanh PCM Signed 16-bit Mono về lại ESP32 qua WebSocket binary frames.
    Phân mảnh luồng PCM thành từng frame 20ms (640 bytes).
    Để tránh hiện tượng underrun giật rè do Windows timer resolution (~15.6ms):
    1. Burst trước ~25 frames (~500ms audio) không delay để nạp đầy RingBuffer của ESP32.
    2. Sau đó truyền với nhịp độ nhanh hơn tốc độ tiêu thụ (~5ms sleep) để buffer luôn dồi dào,
       loại bỏ 100% tình trạng thiếu hụt dữ liệu I2S DMA.
    """
    CHUNK_SIZE = 640  # 20ms audio frame = 320 samples * 2 bytes
    total_bytes = len(pcm_data)
    total_chunks = (total_bytes + CHUNK_SIZE - 1) // CHUNK_SIZE
    duration_sec = (total_bytes // 2) / sample_rate

    logger.info("==================================================")
    logger.info("   [MILESTONE 12] AUDIO DOWNLINK STREAMING (PC -> ESP32)")
    logger.info("==================================================")
    logger.info(f"Total PCM   : {total_bytes} bytes ({duration_sec:.2f}s audio)")
    logger.info(f"Frame Size  : {CHUNK_SIZE} bytes (20ms / frame)")
    logger.info(f"Total Frames: {total_chunks} frames")
    logger.info(f"Pacing      : Burst pre-buffer (25 frames) + smooth stream")
    logger.info("--------------------------------------------------")

    # 1. Gửi thông điệp JSON bắt đầu audio downlink
    start_payload = {
        "type": "audio_downlink_start",
        "sample_rate": sample_rate,
        "channels": channels,
        "format": "pcm_s16le",
        "total_bytes": total_bytes,
        "total_frames": total_chunks,
        "frame_size": CHUNK_SIZE,
        "duration_sec": round(duration_sec, 2)
    }
    await websocket.send(json.dumps(start_payload, ensure_ascii=False))

    # Nghỉ 40ms để ESP32 chuẩn bị buffer
    await asyncio.sleep(0.04)

    # 2. Stream từng frame binary 640 bytes
    start_time = time.time()
    frames_sent = 0
    BURST_COUNT = 25  # Gửi ngay 25 frames đầu tiên (~500ms)

    for i in range(0, total_bytes, CHUNK_SIZE):
        chunk = pcm_data[i : i + CHUNK_SIZE]
        await websocket.send(chunk)
        frames_sent += 1
        
        # Chỉ sleep sau khi đã burst đủ 25 frames pre-buffer
        if frames_sent > BURST_COUNT:
            await asyncio.sleep(0.005)

    elapsed = time.time() - start_time
    throughput_kbps = (total_bytes / 1024.0) / max(elapsed, 0.001)

    # 3. Gửi thông điệp JSON kết thúc audio downlink
    end_payload = {
        "type": "audio_downlink_end",
        "total_frames_sent": frames_sent,
        "total_bytes_sent": total_bytes,
        "elapsed_sec": round(elapsed, 2),
        "throughput_kbps": round(throughput_kbps, 2)
    }
    await websocket.send(json.dumps(end_payload, ensure_ascii=False))

    logger.info("--------------------------------------------------")
    logger.info("Downlink Streaming Completed Successfully!")
    logger.info(f"Frames Sent : {frames_sent}/{total_chunks}")
    logger.info(f"Bytes Sent  : {total_bytes} bytes")
    logger.info(f"Time Taken  : {elapsed:.2f}s (Throughput: {throughput_kbps:.1f} KB/s, Audio: {duration_sec:.2f}s)")
    logger.info("==================================================")
    logger.info(f"Throughput  : {throughput_kbps:.1f} KB/s")
    logger.info("==================================================")
    return end_payload

CONNECTED_CLIENTS = set()

async def handle_client(websocket):
    client_ip = websocket.remote_address[0] if websocket.remote_address else "Unknown"
    CONNECTED_CLIENTS.add(websocket)
    logger.info(f"Client connected: {client_ip} (Total connected: {len(CONNECTED_CLIENTS)})")

    # Trạng thái phiên âm thanh (Milestone 6 & 7)
    is_streaming_audio = False
    audio_frame_count = 0
    total_audio_frames = 0
    pcm_buffer = bytearray()
    sample_rate = 16000
    channels = 1

    try:
        async for message in websocket:
            # 1. Nhận Text Frame (JSON Handshake & Session Control)
            if isinstance(message, str):
                logger.info(f"RX text: {message}")
                try:
                    data = json.loads(message)
                    msg_type = data.get("type")

                    # Milestone 4: session_start -> session_ack
                    if msg_type == "session_start":
                        device_id = data.get("device_id", "esp32-001")
                        sample_rate = data.get("sample_rate", 16000)
                        channels = data.get("channels", 1)
                        fmt = data.get("format", "pcm_s16le")

                        logger.info(f"RX session_start from device={device_id}, rate={sample_rate}, ch={channels}, fmt={fmt}")

                        ack_payload = {
                            "type": "session_ack",
                            "device_id": device_id,
                            "sample_rate": sample_rate,
                            "channels": channels,
                            "format": fmt,
                        }
                        ack_str = json.dumps(ack_payload)
                        logger.info(f"TX session_ack: {ack_str}")
                        await websocket.send(ack_str)

                    # Milestone 4: ping -> pong
                    elif msg_type == "ping":
                        logger.info("RX ping")
                        pong_payload = {"type": "pong"}
                        pong_str = json.dumps(pong_payload)
                        logger.info(f"TX pong: {pong_str}")
                        await websocket.send(pong_str)

                    # Milestone 6 & 7: audio_start -> bắt đầu ghi vào buffer PCM
                    elif msg_type == "audio_start":
                        is_streaming_audio = True
                        audio_frame_count = 0
                        total_audio_frames = 0
                        pcm_buffer.clear()
                        sample_rate = data.get("sample_rate", 16000)
                        channels = data.get("channels", 1)
                        fmt = data.get("format", "pcm_s16le")

                        # Trạng thái theo dõi VAD tự động ngắt câu (Auto End-of-Speech)
                        vad_speech_detected = False
                        vad_speech_dur = 0.0          # Tổng thời lượng người dùng thực sự nói (RMS > 500)
                        vad_silence_sec = 0.0         # Thời gian im lặng sau khi đã nói
                        vad_stop_sent = False
                        session_audio_sec = 0.0       # Tổng thời gian audio đã nhận trong phiên
                        consecutive_speech_chunks = 0 # Đếm số chunk liên tiếp có âm lượng nói

                        logger.info("--------------------------------------------------")
                        logger.info(f"RX audio_start: Starting audio recording session")
                        logger.info(f"Format: {sample_rate} Hz, {channels} ch, {fmt}")
                        logger.info("VAD Auto End-of-Speech: Active (Min Speech: 0.4s, Silence: 1.3s, Min Session: 2.2s)")
                        logger.info("--------------------------------------------------")

                    # Milestone 7: audio_end -> Lưu file WAV & Milestone 9: STT Transcribe
                    elif msg_type == "audio_end":
                        is_streaming_audio = False
                        logger.info(f"RX audio_end: Saving WAV file from {len(pcm_buffer)} bytes PCM...")
                        wav_path = save_pcm_to_wav(pcm_buffer, sample_rate, channels)
                        pcm_buffer.clear()

                        if wav_path:
                            try:
                                logger.info("Transcribing audio with STT Engine (faster-whisper)...")
                                stt_text = await asyncio.to_thread(transcribe, wav_path)
                                logger.info("==================================================")
                                logger.info("   [MILESTONE 9] SPEECH-TO-TEXT (STT) TRANSCRIPTION")
                                logger.info("==================================================")
                                logger.info(f"Audio File  : {os.path.basename(wav_path)}")
                                logger.info(f"Recognized  : \"{stt_text}\"")
                                logger.info("==================================================")

                                # Phản hồi kết quả STT về lại cho ESP32 qua WebSocket JSON
                                stt_payload = {
                                    "type": "stt_result",
                                    "text": stt_text,
                                    "wav_file": os.path.basename(wav_path)
                                }
                                await websocket.send(json.dumps(stt_payload, ensure_ascii=False))

                                # Milestone 10: Trợ lý AI (LLM Engine) tạo câu trả lời
                                if stt_text and stt_text.strip():
                                    logger.info("Generating AI response with LLM Engine...")
                                    llm_reply = await asyncio.to_thread(generate_response, stt_text)
                                    logger.info("==================================================")
                                    logger.info("   [MILESTONE 10] AI LLM RESPONSE")
                                    logger.info("==================================================")
                                    logger.info(f"User Query  : \"{stt_text}\"")
                                    logger.info(f"AI Answer   : \"{llm_reply}\"")
                                    logger.info("==================================================")

                                    # Gửi kết quả LLM về lại ESP32 qua WebSocket JSON
                                    llm_payload = {
                                        "type": "llm_result",
                                        "user_query": stt_text,
                                        "text": llm_reply
                                    }
                                    await websocket.send(json.dumps(llm_payload, ensure_ascii=False))

                                    # Milestone 11: Text-to-Speech (TTS Engine) tổng hợp giọng nói
                                    if llm_reply and llm_reply.strip():
                                        try:
                                            logger.info("Synthesizing speech with TTS Engine...")
                                            tts_pcm = await asyncio.to_thread(synthesize, llm_reply)
                                            tts_duration = (len(tts_pcm) // 2) / 16000

                                            # Lưu file WAV vào sessions/ để nghe nghiệm thu giọng nói AI
                                            tts_filename = f"tts_reply_{datetime.now().strftime('%Y%m%d_%H%M%S')}.wav"
                                            tts_wav_path = os.path.join(SESSIONS_DIR, tts_filename)
                                            with wave.open(tts_wav_path, "wb") as wf:
                                                wf.setnchannels(1)
                                                wf.setsampwidth(2)
                                                wf.setframerate(16000)
                                                wf.writeframes(tts_pcm)

                                            logger.info("==================================================")
                                            logger.info("   [MILESTONE 11] TEXT-TO-SPEECH (TTS) SYNTHESIZED")
                                            logger.info("==================================================")
                                            logger.info(f"Text Spoken : \"{llm_reply}\"")
                                            logger.info(f"PCM Size    : {len(tts_pcm)} bytes ({tts_duration:.2f}s audio)")
                                            logger.info(f"Saved WAV   : sessions/{tts_filename}")
                                            logger.info(f"Audio Format: 16000 Hz, 1 ch, PCM S16LE")
                                            logger.info("==================================================")

                                            tts_payload = {
                                                "type": "tts_ready",
                                                "text": llm_reply,
                                                "wav_file": tts_filename,
                                                "pcm_bytes": len(tts_pcm),
                                                "duration_sec": round(tts_duration, 2),
                                                "sample_rate": 16000,
                                                "channels": 1
                                            }
                                            await websocket.send(json.dumps(tts_payload, ensure_ascii=False))

                                            # Milestone 12: Stream luồng PCM (Downlink) về lại ESP32 qua WebSocket
                                            if tts_pcm and len(tts_pcm) > 0:
                                                await stream_audio_downlink(websocket, tts_pcm, sample_rate=16000, channels=1)
                                        except Exception as ex_tts:
                                            logger.error(f"TTS / Downlink error: {ex_tts}")
                            except Exception as ex:
                                logger.error(f"STT / LLM / TTS / Downlink pipeline error: {ex}")

                    # Milestone 12: Lệnh trigger kiểm tra audio downlink theo yêu cầu
                    elif msg_type in ("test_downlink", "trigger_downlink"):
                        logger.info("RX trigger_downlink: Requesting test audio downlink stream to ESP32...")
                        test_text = data.get("text", "Xin chào bạn! Đây là âm thanh kiểm tra loa thông minh ESP32 sau khi tối ưu bộ đệm.")
                        test_pcm = await asyncio.to_thread(synthesize, test_text)
                        if test_pcm:
                            for client in list(CONNECTED_CLIENTS):
                                try:
                                    asyncio.create_task(stream_audio_downlink(client, test_pcm, sample_rate=16000, channels=1))
                                except Exception as err:
                                    logger.error(f"Error streaming downlink to client: {err}")

                    else:
                        logger.info(f"RX other message type: {msg_type}")
                        echo_payload = {"type": "ack", "received": msg_type}
                        await websocket.send(json.dumps(echo_payload))

                except json.JSONDecodeError:
                    logger.warning(f"Malformed JSON: {message}")
                    await websocket.send(json.dumps({"type": "error", "message": "Invalid JSON"}))

            # 2. Nhận Binary Frame
            elif isinstance(message, bytes):
                frame_len = len(message)

                # Trường hợp A: Milestone 5 (Dummy loopback test frame: 256 bytes)
                if not is_streaming_audio and frame_len == 256:
                    logger.info(f"RX binary test frame: {frame_len} bytes")
                    await websocket.send(message)
                    logger.info(f"TX binary test frame echo: {frame_len} bytes")

                # Trường hợp B: Milestone 6 & 7 (PCM audio streaming)
                elif is_streaming_audio:
                    pcm_buffer.extend(message)
                    total_audio_frames += 1
                    audio_frame_count += 1

                    # Tính toán RMS thời gian thực để phát hiện ngắt câu (Auto End-of-Speech VAD)
                    if len(message) >= 320:
                        samples = np.frombuffer(message, dtype=np.int16)
                        chunk_rms = float(np.sqrt(np.mean(samples.astype(np.float32)**2)))
                        chunk_dur = len(samples) / float(sample_rate)
                        session_audio_sec += chunk_dur

                        # Bỏ qua 250ms đầu tiên của phiên để loại bỏ hoàn toàn nhiễu khởi động mic
                        if session_audio_sec > 0.25:
                            if chunk_rms > 500.0:
                                consecutive_speech_chunks += 1
                                # Cần ít nhất 3 chunk liên tiếp (~150ms - 200ms) có âm lượng nói
                                # để công nhận là người dùng đang nói thực sự (triệt tiêu 100% tiếng bụp/click ngẫu nhiên)
                                if consecutive_speech_chunks >= 3:
                                    if not vad_speech_detected:
                                        vad_speech_detected = True
                                        logger.info(f"[VAD] Human speech detected! (RMS: {chunk_rms:.1f})")
                                    vad_speech_dur += chunk_dur
                                    vad_silence_sec = 0.0
                            else:
                                consecutive_speech_chunks = 0
                                if vad_speech_detected:
                                    # Người dùng hạ giọng hoặc ngừng nói (mức yên tĩnh < 350 RMS)
                                    if chunk_rms < 350.0:
                                        vad_silence_sec += chunk_dur

                                        # Điều kiện tự động ngắt câu:
                                        # 1. Đã phát hiện người dùng nói thực ít nhất 0.4 giây
                                        # 2. Đã im lặng ít nhất 1.3 giây sau câu nói
                                        # 3. Tổng phiên tối thiểu 2.2 giây (đảm bảo không ngắt sớm)
                                        if (
                                            vad_speech_dur >= 0.4
                                            and vad_silence_sec >= 1.3
                                            and session_audio_sec >= 2.2
                                            and not vad_stop_sent
                                        ):
                                            vad_stop_sent = True
                                            logger.info(
                                                f"[VAD] End-of-Speech confirmed: spoke {vad_speech_dur:.2f}s, silence {vad_silence_sec:.2f}s. "
                                                f"Triggering stop_recording to ESP32..."
                                            )
                                            stop_payload = {"type": "stop_recording", "reason": "vad_silence"}
                                            try:
                                                await websocket.send(json.dumps(stop_payload))
                                            except Exception as ex_stop:
                                                logger.warning(f"Failed to send stop_recording: {ex_stop}")

                    # Log định kỳ mỗi ~1.0 giây âm thanh
                    if audio_frame_count >= 10:
                        duration_sec = len(pcm_buffer) / (sample_rate * 2)
                        logger.info(
                            f"Streaming active: received {len(pcm_buffer) / 1024:.1f} KB (~{duration_sec:.1f}s audio)"
                        )
                        audio_frame_count = 0
                else:
                    logger.info(f"RX binary frame: {frame_len} bytes (stream not active)")

    except Exception as e:
        logger.info(f"Client disconnected ({client_ip}): {e}")
    finally:
        CONNECTED_CLIENTS.discard(websocket)
        # Nếu ngắt kết nối mà buffer vẫn còn âm thanh -> vẫn lưu ra file WAV và STT
        if len(pcm_buffer) > 0:
            logger.info("Client disconnected unexpectedly. Auto-saving accumulated audio to WAV...")
            wav_path = save_pcm_to_wav(pcm_buffer, sample_rate, channels)
            pcm_buffer.clear()
            if wav_path:
                try:
                    stt_text = await asyncio.to_thread(transcribe, wav_path)
                    logger.info(f"[MILESTONE 9] STT Result on disconnect: \"{stt_text}\"")
                    if stt_text and stt_text.strip():
                        llm_reply = await asyncio.to_thread(generate_response, stt_text)
                        logger.info(f"[MILESTONE 10] LLM Response on disconnect: \"{llm_reply}\"")
                except Exception as ex:
                    logger.error(f"STT / LLM Error on disconnect: {ex}")
        logger.info(f"Session finished for client: {client_ip}")

async def main():
    logger.info("==================================================")
    logger.info("   Smart Speaker WebSocket AI Server")
    logger.info("   Milestone 4 - 8: Audio Pipeline")
    logger.info("   Milestone 9    : Speech-to-Text (STT Engine)")
    logger.info("   Milestone 10   : AI Assistant (LLM Engine)")
    logger.info("   Milestone 11   : Text-to-Speech (TTS Engine)")
    logger.info("   Milestone 12   : PC -> ESP32 Downlink Audio Streaming")
    logger.info(f"   Listening on   : {HOST}:{PORT}")
    logger.info(f"   Sessions dir   : {SESSIONS_DIR}")
    logger.info("==================================================")

    # Khởi động và tải trước mô hình STT vào RAM
    logger.info("Pre-loading Whisper model into RAM for low-latency STT...")
    await asyncio.to_thread(get_stt_engine().load_model)
    logger.info("STT Engine loaded and ready for transcription!")

    # Khởi động LLM Engine
    get_llm_engine()
    logger.info("LLM Engine ready for conversation!")

    # Khởi động TTS Engine
    get_tts_engine()
    logger.info("TTS Engine ready for synthesis!")
    logger.info("Waiting for ESP32 connection (ws://192.168.88.64:8765)...")

    import websockets
    async with websockets.serve(
        handle_client,
        HOST,
        PORT,
        max_size=10 * 1024 * 1024,
        max_queue=1024,
        ping_interval=30,
        ping_timeout=30
    ):
        await asyncio.Future()

if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        logger.info("\nServer stopped by user.")
