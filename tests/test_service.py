import asyncio
from types import SimpleNamespace

import pytest

from companion.__main__ import run, control
from companion.players import Players
from companion.session import Pairing
from receiver import Receiver


async def frames(enabled):
    while enabled:
        yield bytes([42]) * 33
        await asyncio.sleep(0.02)


@pytest.mark.asyncio
@pytest.mark.parametrize("music,audio", [(True, True), (False, True), (True, False)])
async def test_loopback(tmp_path, music, audio):
    calls = []
    players = Players()
    if music:
        players.update(
            "app",
            ":1",
            dict(PlaybackStatus="Playing", CanControl=True, CanPause=True, Metadata={"xesam:title": "Afterglow"}),
            0,
        )

    async def dispatch(generation, action):
        assert action == "play_pause"
        calls.append("pause")
        return True

    async def load(track, url):
        return music

    players.dispatch = dispatch
    players.watch = asyncio.Event().wait
    art = SimpleNamespace(load=load, jpeg=b"cover", rgb="#123456")
    pairing = Pairing(tmp_path)
    path = tmp_path / "control"
    ready = asyncio.get_running_loop().create_future()
    task = asyncio.create_task(
        run(path, players, frames(audio), art, pairing=pairing, host="127.0.0.1", port=0, advertise=False, ready=ready)
    )
    try:
        port = await asyncio.wait_for(ready, 3)
        assert path.stat().st_mode & 0o077 == 0
        receiver = Receiver()
        await asyncio.wait_for(receiver.exercise(port, tmp_path, pairing, control, music, audio), 5)
        if music and audio:
            assert receiver.title == "Afterglow" and receiver.frames > 0 and calls == ["pause"]
        elif music:
            assert calls == ["pause"] and receiver.frames == 0
        else:
            assert receiver.title == "System audio" and receiver.frames > 0 and not calls
    finally:
        task.cancel()
        with pytest.raises(asyncio.CancelledError):
            await task
    assert not path.exists()


@pytest.mark.asyncio
async def test_watch_retries_subscription(monkeypatch):
    from companion import __main__ as service

    attempts = []

    async def watch():
        attempts.append(1)
        if len(attempts) == 1:
            raise RuntimeError("MPRIS subscription failed")
        raise asyncio.CancelledError

    monkeypatch.setattr(service, "RETRY_SECONDS", 0)
    with pytest.raises(asyncio.CancelledError):
        await asyncio.wait_for(service._watch(SimpleNamespace(watch=watch)), 1)
    assert len(attempts) == 2
