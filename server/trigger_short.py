import asyncio
import websockets
import json
import math
import struct

async def main():
    print("Connecting to ws://127.0.0.1:8765...")
    async with websockets.connect("ws://127.0.0.1:8765") as ws:
        # Gửi trigger_downlink với câu nói ngắn và âm lượng đã chỉnh
        msg = {
            "type": "trigger_downlink",
            "text": "Alo alo một hai ba bốn. Xin chào bạn!"
        }
        await ws.send(json.dumps(msg))
        print("Sent trigger downlink command. Waiting 5s...")
        await asyncio.sleep(5)

if __name__ == "__main__":
    asyncio.run(main())
