"""PipeWire output monitor. Only normalized levels leave this module."""

import asyncio
from collections.abc import AsyncIterator
from contextlib import aclosing, asynccontextmanager
import re

import numpy as np

_RATE = 48000
_SIZE = 4096
_HOP = 800
_RETRY = 1.0
_WINDOW = np.hanning(_SIZE)[:, None]
_FREQ = np.fft.rfftfreq(_SIZE, 1 / _RATE)
_EDGES = np.geomspace(40, 16000, 32)
# Use the closest bin where a low-frequency band is narrower than one bin.
_START = np.searchsorted(_FREQ, _EDGES[:-1])
_STOP = np.searchsorted(_FREQ, _EDGES[1:])
_START = np.where(_START == _STOP, np.rint(np.sqrt(_EDGES[:-1] * _EDGES[1:]) * _SIZE / _RATE).astype(int), _START)
_STOP = np.maximum(_START + 1, _STOP)


def analyze(stereo: np.ndarray) -> bytes:
    """Map a 4096-frame stereo float window to 31 bands and L/R RMS, -60 to 0 dBFS."""
    if stereo.shape != (_SIZE, 2):
        raise ValueError("expected 4096 stereo frames")
    spectrum = np.abs(np.fft.rfft(stereo * _WINDOW, axis=0)).max(axis=1)
    spectrum *= 2 / _WINDOW.sum()
    bands = [spectrum[a:b].max() for a, b in zip(_START, _STOP)]
    rms = np.sqrt(np.mean(np.square(stereo), axis=0))
    db = 20 * np.log10(np.maximum(np.concatenate((bands, rms)), 0.001))
    return np.rint(np.clip(1 + db / 60, 0, 1) * 255).astype(np.uint8).tobytes()


@asynccontextmanager
async def _process(*args):
    proc = await asyncio.create_subprocess_exec(
        *args, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL
    )
    try:
        yield proc
    finally:
        if proc.returncode is None:
            try:
                proc.kill()
            except ProcessLookupError:
                pass
            await proc.communicate()


async def _sink() -> str | None:
    async with _process("wpctl", "inspect", "@DEFAULT_AUDIO_SINK@") as proc:
        output, _ = await asyncio.wait_for(proc.communicate(), 2)
        props = dict(re.findall(r'(media\.class|node\.name)\s*=\s*"([^"]+)"', output.decode(errors="replace")))
        if proc.returncode == 0 and props.get("media.class") == "Audio/Sink":
            return props.get("node.name")
    return None


def _command(name: str) -> list[str]:
    return [
        "pw-cat",
        "--record",
        "--target",
        name,
        "--properties",
        "{ stream.capture.sink=true node.dont-fallback=true node.dont-reconnect=true }",
        "--rate",
        str(_RATE),
        "--channels",
        "2",
        "--channel-map",
        "stereo",
        "--format",
        "f32",
        "--latency",
        str(_HOP),
        "-",
    ]


async def _frames(reader: asyncio.StreamReader) -> AsyncIterator[bytes]:
    window = np.zeros((_SIZE, 2), dtype=np.float32)
    while True:
        chunk = await asyncio.wait_for(reader.readexactly(_HOP * 8), 2)
        window[:-_HOP] = window[_HOP:]
        window[-_HOP:] = np.frombuffer(chunk, np.float32).reshape(-1, 2)
        yield analyze(window)


async def _capture(name: str) -> AsyncIterator[bytes]:
    async with _process(*_command(name)) as proc:
        loop = asyncio.get_running_loop()
        check = loop.time() + 1
        async with aclosing(_frames(proc.stdout)) as frames:
            async for levels in frames:
                if loop.time() >= check:
                    if await _sink() != name:
                        return
                    check = loop.time() + 1
                yield levels


async def _routes() -> AsyncIterator[bytes]:
    """Yield level packets or empty bytes on loss. Close the iterator on shutdown."""
    while True:
        try:
            name = await _sink()
            if name:
                async with aclosing(_capture(name)) as stream:
                    async for levels in stream:
                        yield levels
                continue
        except (OSError, EOFError, asyncio.TimeoutError):
            pass
        yield b""
        await asyncio.sleep(_RETRY)


async def _paced(source: AsyncIterator[bytes]) -> AsyncIterator[bytes]:
    """Drain capture continuously, keeping just the newest measurement."""
    ready = asyncio.Event()
    latest = None

    async def pump():
        nonlocal latest
        try:
            async with aclosing(source):
                async for levels in source:
                    latest = levels
                    ready.set()
        finally:
            ready.set()

    loop = asyncio.get_running_loop()
    task = asyncio.create_task(pump())
    deadline = loop.time()
    try:
        while True:
            await ready.wait()
            while loop.time() < deadline:
                await asyncio.sleep(deadline - loop.time())
            if latest is not None:
                levels, latest = latest, None
                ready.clear()
                deadline = loop.time() + _HOP / _RATE
                yield levels
            if task.done() and latest is None:
                await task
                return
    finally:
        task.cancel()
        await asyncio.gather(task, return_exceptions=True)


async def monitor() -> AsyncIterator[bytes]:
    """Yield at most 60 measurements per second or empty bytes on sink loss."""
    async with aclosing(_paced(_routes())) as stream:
        async for levels in stream:
            yield levels
