import asyncio
import websockets
import json

async def main():
    async with websockets.connect("ws://127.0.0.1:8765") as ws:
        msg = {
            "type": "trigger_downlink",
            "text": "Xin chào bạn! Loa thông minh ESP32 đã phát âm thanh tiếng Việt rất rõ ràng, trong trẻo và không còn bị rè nữa."
        }
        await ws.send(json.dumps(msg))
        print("Trigger command sent successfully! Listening for server response...")
        await asyncio.sleep(2)

if __name__ == "__main__":
    asyncio.run(main())
