"""Exercise real loopback transport and native model with simulated desktop inputs."""

import asyncio
import base64
import ctypes
import json
from pathlib import Path
import socket
import ssl
import subprocess
from types import SimpleNamespace

import pytest
from websockets.asyncio.client import connect

from companion.__main__ import control, run
from companion.players import Players
from companion.session import Pairing
from companion.wire import decode


@pytest.fixture
def native(tmp_path):
    lib = tmp_path / "bridge.so"
    root = Path(__file__).resolve().parents[1]
    subprocess.run(
        [
            "cc",
            "-shared",
            "-fPIC",
            "-std=c11",
            "-Wall",
            "-Werror",
            "-Icomponents/app_remote/include",
            "tests/bridge.c",
            "components/app_remote/model.c",
            "components/app_remote/levels.c",
            "-lm",
            "-o",
            lib,
        ],
        cwd=root,
        check=True,
    )
    model = ctypes.CDLL(str(lib))
    model.title.restype = ctypes.c_char_p
    for name in ("start", "snapshot", "sample", "offline"):
        getattr(model, name).restype = None
    model.start()
    return model


async def samples():
    while True:
        yield bytes([200]) * 33
        await asyncio.sleep(0.02)


async def replay(directory, model, trace):
    players = Players()
    players.watch = asyncio.Event().wait
    loading = asyncio.Event()
    cancelled = asyncio.Event()
    art = SimpleNamespace(rgb="#123456", jpeg=b"B")

    async def load(track, url):
        if url == "file:///A":
            loading.set()
            try:
                await asyncio.Event().wait()
            finally:
                cancelled.set()
        return True

    art.load = load

    def play(title):
        players.update(
            "player",
            ":1.2",
            dict(
                PlaybackStatus="Playing",
                CanControl=True,
                CanGoNext=True,
                Metadata={"xesam:title": title, "mpris:artUrl": "file:///" + title},
            ),
            0,
        )

    async def dispatch(generation, action):
        trace.actions.append(action)
        play("B")
        return True

    play("A")
    players.dispatch = dispatch
    path = directory / "control"
    pairing = Pairing(directory)
    ready = asyncio.get_running_loop().create_future()
    task = asyncio.create_task(
        run(path, players, samples(), art, pairing=pairing, host="127.0.0.1", port=0, advertise=False, ready=ready)
    )
    try:
        port = await ready
        context = ssl.create_default_context(cafile=str(directory / "cert.pem"))
        context.check_hostname = False
        auth = dict(pin=pairing.fingerprint)
        for attempt in range(2):
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
                udp.bind(("127.0.0.1", 0))
                udp.setblocking(False)
                async with connect(f"wss://127.0.0.1:{port}", ssl=context) as ws:
                    await ws.send(json.dumps(dict(type="hello", version=1, udp_port=udp.getsockname()[1], **auth)))
                    if not attempt:
                        while not pairing.pending:
                            await asyncio.sleep(0.01)
                        assert await control(path, "pair", lambda _: "yes")
                    welcome = json.loads(await ws.recv())
                    if not attempt:
                        auth = dict(token=welcome["token"])
                        session = welcome["session"]
                    else:
                        assert welcome["session"] != session
                    await exercise(ws, udp, welcome, model, trace, attempt, loading)
            if not attempt:
                assert cancelled.is_set()
                model.offline(1500)
                assert model.gesture(360, 360, 1600) == 0
        trace.track = model.title().decode()
    finally:
        task.cancel()
        await asyncio.gather(task, return_exceptions=True)


async def exercise(ws, udp, welcome, model, trace, attempt, loading):
    def apply(msg, ms):
        assert msg["type"] == "snapshot" and msg["audio_available"]
        model.snapshot(
            msg["title"].encode(), msg["track"].encode(), msg["generation"], int("next" in msg["actions"]), 1, ms
        )

    now = attempt * 2000
    snap = json.loads(await ws.recv())
    apply(snap, now)
    assert model.title() == (b"B" if attempt else b"A")
    packet = await asyncio.get_running_loop().sock_recv(udp, 1024)
    session, _, _, levels = decode(bytes.fromhex(welcome["key_hex"]), packet)
    assert session == int(welcome["session"])
    model.sample(levels, now)
    assert model.meter(now + 100) > 180
    if not attempt:
        await loading.wait()
        assert model.gesture(360, 120, 110) == 0
        assert model.gesture(240, 240, 160) == 0
        action = {4: "next"}[model.gesture(360, 360, 210)]
        await ws.send(
            json.dumps(dict(type="command", id=1, generation=snap["generation"], track=snap["track"], action=action))
        )
        # Drop subsequent datagrams and advance the native clock through release.
        assert model.meter(1300) < 1
    acknowledged = bool(attempt)
    while True:
        msg = json.loads(await ws.recv())
        if msg["type"] == "ack":
            assert msg["ok"] and msg["id"] == 1
            acknowledged = True
        elif msg["type"] == "snapshot":
            apply(msg, now + 1400)
            trace.stale_frames += model.title() != b"B"
        else:
            assert msg["type"] == "art"
            valid = (
                model.matches(msg["generation"], msg["track"].encode())
                and base64.b64decode(msg["data"]) == model.title() == b"B"
            )
            trace.stale_frames += not valid
            if valid:
                assert acknowledged
                return


@pytest.mark.asyncio
async def test_timeline(tmp_path, native):
    trace = SimpleNamespace(actions=[], stale_frames=0)
    await asyncio.wait_for(replay(tmp_path, native, trace), 8)
    assert trace.actions == ["next"] and trace.track == "B" and trace.stale_frames == 0
