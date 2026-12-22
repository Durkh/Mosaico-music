import asyncio
import json
import socket
import ssl
from contextlib import asynccontextmanager, suppress
from types import SimpleNamespace

import pytest
from websockets.asyncio.client import connect
from websockets.exceptions import ConnectionClosed

from companion.players import Players
from companion.session import Pairing, serve
from companion.wire import decode

HOST = "127.0.0.1"
pytestmark = pytest.mark.asyncio


async def frames():
    while True:
        yield bytes(33)
        await asyncio.sleep(.01)


async def load(track, url):
    return True


@asynccontextmanager
async def server(path, source=frames):
    pairing = Pairing(path)
    ready = asyncio.get_running_loop().create_future()
    art = SimpleNamespace(load=load, jpeg=bytes(9000), rgb="#8800ff")
    task = asyncio.create_task(serve(Players(), source(), art, pairing=pairing,
                                    host=HOST, port=0, advertise=False, ready=ready))
    try:
        port = await asyncio.wait_for(ready, 3)
        context = ssl.create_default_context(cafile=str(path / "cert.pem"))
        context.check_hostname = False
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
            udp.bind((HOST, 0))
            udp.settimeout(2)
            yield pairing, connect(f"wss://{HOST}:{port}", ssl=context), udp
    finally:
        task.cancel()
        with suppress(asyncio.CancelledError):
            await task


async def hello(ws, udp, **fields):
    await ws.send(json.dumps(dict(type="hello", version=1, udp_port=udp.getsockname()[1], **fields)))


async def receive(ws):
    return json.loads(await asyncio.wait_for(ws.recv(), 2))


async def pair(ws, pairing, udp):
    await hello(ws, udp, pin=pairing.fingerprint)
    for _ in range(100):
        if pairing.pending:
            break
        await asyncio.sleep(.01)
    assert pairing.pending == HOST
    assert await pairing.approve()
    return await receive(ws)


async def test_reconnect(tmp_path):
    async with server(tmp_path) as (pairing, client, udp):
        async with client as ws:
            first = await pair(ws, pairing, udp)
            assert (await receive(ws))["title"] == "System audio"
            packet, peer = await asyncio.wait_for(asyncio.to_thread(udp.recvfrom, 74), 2)
            assert peer[0] == HOST
            assert decode(bytes.fromhex(first["key_hex"]), packet)[0] == int(first["session"])
        assert (tmp_path / "token").stat().st_mode & 0o077 == 0
    async with server(tmp_path) as (pairing, client, udp):
        async with client as ws:
            await hello(ws, udp, token=first["token"])
            second = await receive(ws)
            assert first["session"] != second["session"]
            with pytest.raises(ValueError):
                decode(bytes.fromhex(second["key_hex"]), packet)
            await pairing.revoke()
            await asyncio.wait_for(ws.wait_closed(), 2)
        async with client as ws:
            await hello(ws, udp, token=first["token"])
            with pytest.raises(ConnectionClosed):
                await receive(ws)


async def test_refusal(tmp_path):
    async with server(tmp_path) as (pairing, client, udp):
        assert not await pairing.approve()
        for fields in (dict(pin="bad"), dict(token="bad"), dict(pin=pairing.fingerprint, udp_host="192.0.2.1")):
            async with client as ws:
                await hello(ws, udp, **fields)
                with pytest.raises(ConnectionClosed):
                    await receive(ws)
        assert not pairing.pending


async def test_ack_during_art(tmp_path):
    async with server(tmp_path) as (pairing, client, udp):
        async with client as ws:
            await pair(ws, pairing, udp)
            snapshot = await receive(ws)
            assert snapshot["type"] == "snapshot"
            await ws.send(json.dumps(dict(type="command", id=1, generation=-1,
                                          track="", action="next")))
            messages = []
            while len([m for m in messages if m["type"] == "art"]) < 2:
                messages.append(await receive(ws))
            assert dict(type="ack", id=1, ok=False) in messages[:-1]
            assert [m["offset"] for m in messages if m["type"] == "art"] == [0, 8192]


async def test_audio_stall_and_recovery(tmp_path):
    samples = asyncio.Queue()

    async def source():
        while True:
            yield await samples.get()

    async def availability(ws):
        while True:
            msg = await receive(ws)
            if msg["type"] == "snapshot":
                return msg["audio_available"]

    async with server(tmp_path, source) as (pairing, client, udp):
        async with client as ws:
            await pair(ws, pairing, udp)
            assert not await availability(ws)
            await samples.put(bytes(33))
            assert await availability(ws)
            assert not await availability(ws)
            await samples.put(bytes(33))
            assert await availability(ws)


async def test_pending_timeout(tmp_path, monkeypatch):
    monkeypatch.setattr("companion.session.PAIR_TIMEOUT", .2)
    async with server(tmp_path) as (pairing, client, udp):
        async with client as ws:
            await hello(ws, udp, pin=pairing.fingerprint)
            for _ in range(20):
                if pairing.pending:
                    break
                await asyncio.sleep(.005)
            assert pairing.pending == HOST
            with pytest.raises(ConnectionClosed):
                await receive(ws)
            assert not await pairing.approve()
            assert not (tmp_path / "token").exists()


async def test_snapshot_timing():
    from companion.session import _snapshot_due
    old = dict(status="playing", position_ms=300, duration_ms=10000)
    assert not _snapshot_due(old, dict(old, position_ms=550), 250)
    assert not _snapshot_due(old, dict(old, position_ms=800), 250)
    assert _snapshot_due(old, dict(old, position_ms=801), 250)
    assert _snapshot_due(old, dict(old, position_ms=5300), 5000)
    assert _snapshot_due(old, dict(old, status="paused"), 10)
    assert _snapshot_due(old, dict(old, position_ms=None), 10)
