"""Loopback board stand-in."""

import asyncio
import base64
import json
import socket
import ssl

from websockets.asyncio.client import connect


class Receiver:
    frames = 0

    async def exercise(self, port, directory, pairing, control, music, audio):
        from companion.wire import decode

        path = directory / "control"
        context = ssl.create_default_context(cafile=str(directory / "cert.pem"))
        context.check_hostname = False
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
            udp.bind(("127.0.0.1", 0))
            udp.setblocking(False)
            async with connect(f"wss://127.0.0.1:{port}", ssl=context) as ws:
                await ws.send(
                    json.dumps(dict(type="hello", version=1, pin=pairing.fingerprint, udp_port=udp.getsockname()[1]))
                )
                while not pairing.pending:
                    await asyncio.sleep(0.01)
                assert not await control(path, "pair", lambda _: "yes", board_ip="127.0.0.2")
                assert await control(path, "pair", lambda _: "yes", board_ip="127.0.0.1")
                welcome = json.loads(await ws.recv())
                snap = json.loads(await ws.recv())
                self.title = snap["title"]
                assert snap["audio_available"] == audio
                if audio:
                    packet = await asyncio.get_running_loop().sock_recv(udp, 1024)
                    session, _, _, levels = decode(bytes.fromhex(welcome["key_hex"]), packet)
                    assert session == int(welcome["session"]) and levels == bytes([42]) * 33
                    self.frames += 1
                if music:
                    await ws.send(
                        json.dumps(
                            dict(
                                type="command",
                                id=1,
                                generation=snap["generation"],
                                track=snap["track"],
                                action="play_pause",
                            )
                        )
                    )
                    seen = set()
                    while len(seen) < 2:
                        msg = json.loads(await ws.recv())
                        if msg["type"] == "art":
                            assert base64.b64decode(msg["data"]) == b"cover"
                            seen.add("art")
                        if msg["type"] == "ack":
                            assert msg["ok"]
                            seen.add("ack")
                assert await control(path, "revoke")
                await ws.wait_closed()
                assert not (directory / "token").exists()
