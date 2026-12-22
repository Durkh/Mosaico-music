import asyncio
from contextlib import aclosing
import numpy as np
import pytest
from companion import audio


def test_analysis():
    samples = np.zeros((4096, 2))
    assert audio.analyze(samples) == bytes(33)
    samples[:, 0] = np.sin(2 * np.pi * 1000 * np.arange(4096) / 48000)
    levels = audio.analyze(samples)
    assert np.argmax(list(levels[:31])) == 16
    assert levels[-2] > 0 and levels[-1] == 0


@pytest.mark.asyncio
async def test_sink_loss(monkeypatch):
    sinks = iter(["speaker", None, "bluetooth", "speaker"])
    routes = []
    mic_opens = 0

    async def sink():
        return next(sinks)

    async def capture(name):
        nonlocal mic_opens
        args = audio._command(name)
        if not name or "stream.capture.sink=true" not in " ".join(args):
            mic_opens += 1
        routes.append(args[args.index("--target") + 1])
        yield bytes(33)
        raise EOFError

    monkeypatch.setattr(audio, "_sink", sink)
    monkeypatch.setattr(audio, "_capture", capture)
    monkeypatch.setattr(audio, "_RETRY", 0)
    async with aclosing(audio._routes()) as stream:
        assert await anext(stream) == bytes(33)
        assert await anext(stream) == b""
        while len(routes) < 3:
            await anext(stream)
    assert routes == ["speaker", "bluetooth", "speaker"] and mic_opens == 0


@pytest.mark.asyncio
async def test_rate_after_stall():
    reader = asyncio.StreamReader()
    hop = bytes(800 * 8)
    loop = asyncio.get_running_loop()
    async with aclosing(audio._paced(audio._frames(reader))) as frames:
        reader.feed_data(hop)
        assert await anext(frames) == bytes(33)
        loop.call_later(0.06, reader.feed_data, hop)
        assert await anext(frames) == bytes(33)
        previous = loop.time()
        for _ in range(4):
            reader.feed_data(hop)
            assert await anext(frames) == bytes(33)
            now = loop.time()
            assert now - previous >= 1 / 60
            previous = now


@pytest.mark.asyncio
async def test_slow_consumer_skips_stale_frames():
    reader = asyncio.StreamReader()
    async with aclosing(audio._paced(audio._frames(reader))) as frames:
        reader.feed_data(bytes(800 * 8))
        assert await anext(frames) == bytes(33)
        reader.feed_data(bytes(800 * 8 * 4))
        reader.feed_data(np.ones((800 * 6, 2), np.float32).tobytes())
        await asyncio.sleep(0.05)
        assert (await anext(frames))[-2:] == bytes([255, 255])
        reader.feed_eof()
        with pytest.raises(EOFError):
            await anext(frames)
