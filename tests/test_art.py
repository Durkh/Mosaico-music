import asyncio
import io
import socket

import pytest
from PIL import Image

from companion import art


def picture(color="red", size=(40, 60)):
    out = io.BytesIO()
    Image.new("RGB", size, color).save(out, "PNG")
    return out.getvalue()


def test_late_cover():
    current = art.Art("current")
    assert current.accept("current", picture())
    current_rgb = current.rgb
    assert current_rgb == "#ff0000"
    assert not current.accept("previous", picture("blue")) and current.rgb == current_rgb


def test_size_and_grayscale():
    jpeg, rgb = art.prepare(picture("gray"))
    assert rgb == "#8800ff" and len(jpeg) <= 128 * 1024
    with Image.open(io.BytesIO(jpeg)) as image:
        assert image.size == (480, 480) and image.format == "JPEG"


@pytest.mark.parametrize("data", [b"", b"invalid", b"x" * (5 * 1024**2 + 1)])
def test_fallback(data):
    assert art.prepare(data) == (b"", "#8800ff")


@pytest.mark.asyncio
async def test_local(tmp_path):
    path = tmp_path / "a b.png"
    path.write_bytes(picture())
    assert await art.load_mpris(path.as_uri()) == art.prepare(picture())
    path.write_bytes(b"x" * (5 * 1024**2 + 1))
    assert await art.load_mpris(path.as_uri()) == (b"", "#8800ff")


@pytest.mark.asyncio
async def test_superseded(monkeypatch):
    ready = asyncio.Event()

    async def fake(url):
        if url == "old":
            await ready.wait()
        return url.encode(), "#ff0000"

    monkeypatch.setattr(art, "load_mpris", fake)
    current = art.Art()
    pending = asyncio.create_task(current.load("a", "old"))
    await asyncio.sleep(0)
    assert await current.load("a", "new")
    ready.set()
    assert not await pending and current.jpeg == b"new"


@pytest.mark.asyncio
@pytest.mark.parametrize("url", ["", "file://remote/etc/passwd", "http://127.0.0.1",
                                 "https://[::1]", "http://169.254.169.254"])
async def test_unsafe(monkeypatch, url):
    monkeypatch.setattr(socket, "create_connection", lambda *a, **kw: pytest.fail("connected"))
    assert await art.load_mpris(url) == (b"", "#8800ff")


def test_pixel_limit(monkeypatch):
    monkeypatch.setattr(art, "MAX_PIXELS", 2399)
    assert art.prepare(picture()) == (b"", "#8800ff")


@pytest.mark.asyncio
@pytest.mark.parametrize("target", ["file:///tmp/a", "http://10.1.2.3/a"])
async def test_redirect(monkeypatch, target):
    from unittest.mock import MagicMock

    connection = MagicMock()
    response = connection.getresponse.return_value.__enter__.return_value
    response.status = 302
    response.getheader.return_value = target
    monkeypatch.setattr(art, "HTTPConnection", lambda *args: connection)
    connect = MagicMock()
    monkeypatch.setattr(socket, "create_connection", connect)
    monkeypatch.setattr(art, "_file", lambda parts: pytest.fail("file redirect"))
    assert await art.load_mpris("http://8.8.8.8/a") == art.EMPTY
    assert connect.call_count == 1
