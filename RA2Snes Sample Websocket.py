import asyncio
import websockets
import json

WS_PORT = 21477

async def handle_client(ws):
    print("Client connected")

    try:
        while True:
            msg = await ws.recv()
            print("Raw message:", msg)

            try:
                data = json.loads(msg)
                eventtype = data.get("eventtype")
                payload = data.get("data")

                print(f"\n=== EVENT: {eventtype} ===")
                print(json.dumps(payload, indent=4))
                print("==========================\n")

            except json.JSONDecodeError:
                print("Received non‑JSON message")

    except websockets.ConnectionClosed:
        print("Client disconnected")

async def main():
    print(f"Starting WebSocket server on ws://0.0.0.0:{WS_PORT}")
    async with websockets.serve(handle_client, "", WS_PORT):
        await asyncio.Future()

asyncio.run(main())
