"""Artwork for host-selected MPRIS metadata. Never pass device input as a URL."""

import asyncio
import io
import ipaddress
import os
import socket
import ssl
import stat
import sys
import time
from contextlib import suppress
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from http.client import HTTPConnection, HTTPException
from urllib.parse import unquote, urljoin, urlsplit

from PIL import Image, ImageOps

MAX_BYTES = 5 * 1024**2
MAX_PIXELS = 16_000_000
MAX_JPEG = 128 * 1024
TIMEOUT = 3
MAX_REDIRECTS = 4
VIOLET = "#8800ff"
EMPTY = b"", VIOLET


def _color(image):
    thumb = image.resize((32, 32))
    hues = Counter()
    groups = defaultdict(list)
    hsv = thumb.convert("HSV")
    for y in range(thumb.height):
        for x in range(thumb.width):
            hue, saturation, value = hsv.getpixel((x, y))
            if saturation >= 75 and value >= 50:
                hues[hue // 8] += saturation * value
                groups[hue // 8].append(thumb.getpixel((x, y)))
    if not hues:
        return VIOLET
    pixels = groups[hues.most_common(1)[0][0]]
    return "#" + "".join(f"{sum(channel) // len(channel):02x}" for channel in zip(*pixels))


def prepare(data: bytes) -> tuple[bytes, str]:
    """Blocking conversion. Invalid images yield empty artwork and violet lighting."""
    if not data or len(data) > MAX_BYTES:
        return EMPTY
    try:
        with Image.open(io.BytesIO(data), formats=("JPEG", "PNG", "WEBP", "GIF")) as source:
            if source.width * source.height > MAX_PIXELS:
                return EMPTY
            cover = ImageOps.fit(ImageOps.exif_transpose(source).convert("RGB"), (480, 480))
        for quality in (90, 75, 55, 35):
            out = io.BytesIO()
            cover.save(out, "JPEG", quality=quality)
            if out.tell() <= MAX_JPEG:
                return out.getvalue(), _color(cover)
    except (OSError, ValueError, SyntaxError, Image.DecompressionBombError):
        pass
    return EMPTY


def _file(parts):
    if parts.netloc not in ("", "localhost") or not parts.path.startswith("/"):
        return b""
    fd = os.open(unquote(parts.path), os.O_RDONLY | os.O_NONBLOCK | os.O_NOCTTY)
    with os.fdopen(fd, "rb") as stream:
        info = os.fstat(fd)
        if stat.S_ISREG(info.st_mode) and info.st_size <= MAX_BYTES:
            return stream.read(MAX_BYTES + 1)
    return b""


def _public_address(host, port):
    records = socket.getaddrinfo(host, port, type=socket.SOCK_STREAM)
    for record in records:
        ip = ipaddress.ip_address(record[4][0])
        if not ip.is_global or ip.is_multicast or ip.is_reserved:
            raise ValueError("non-public artwork address")
    if not records:
        raise ValueError("unknown artwork address")
    return records[0][4][0]


def _remaining(deadline):
    delay = deadline - time.monotonic()
    if delay <= 0:
        raise TimeoutError
    return delay


def _fetch(url):
    deadline = time.monotonic() + TIMEOUT
    for hop in range(MAX_REDIRECTS + 1):
        parts = urlsplit(url)
        if hop == 0 and parts.scheme == "file":
            return _file(parts)
        if parts.scheme not in ("http", "https") or not parts.hostname or parts.username is not None:
            return b""
        secure = parts.scheme == "https"
        port = parts.port or (443 if secure else 80)
        # Connect only to the vetted numeric address, preserving TLS identity and Host.
        address = _public_address(parts.hostname, port)
        conn = HTTPConnection(parts.hostname, port)
        try:
            conn.sock = socket.create_connection((address, port), timeout=_remaining(deadline))
            if secure:
                conn.sock = ssl.create_default_context().wrap_socket(conn.sock, server_hostname=parts.hostname)
            target = parts.path or "/"
            if parts.query:
                target += "?" + parts.query
            conn.request("GET", target, headers={"Host": parts.netloc, "Connection": "close"})
            with conn.getresponse() as response:
                if response.status in (301, 302, 303, 307, 308):
                    location = response.getheader("Location")
                    if not location:
                        return b""
                    url = urljoin(url, location)
                    continue
                if response.status != 200 or (response.length or 0) > MAX_BYTES:
                    return b""
                data = bytearray()
                while len(data) <= MAX_BYTES:
                    _remaining(deadline)
                    chunk = response.read1(min(65536, MAX_BYTES + 1 - len(data)))
                    if not chunk:
                        return bytes(data)
                    data.extend(chunk)
                return b""
        finally:
            conn.close()
    return b""


def _convert(url):
    try:
        return prepare(_fetch(url))
    except (OSError, HTTPException, ValueError):
        return EMPTY


async def load_mpris(url: str) -> tuple[bytes, str]:
    """A disposable process bounds even blocking DNS, file reads and image decoding."""
    if not url:
        return EMPTY
    deadline = time.monotonic() + TIMEOUT
    try:
        worker = await asyncio.create_subprocess_exec(
            sys.executable,
            "-I",
            __file__,
            stdin=asyncio.subprocess.PIPE,
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.DEVNULL,
        )
        try:
            remaining = _remaining(deadline)
            output, _ = await asyncio.wait_for(worker.communicate(url.encode()), remaining)
            if worker.returncode or len(output) < 7:
                return EMPTY
            return output[7:], output[:7].decode("ascii")
        finally:
            if worker.returncode is None:
                with suppress(ProcessLookupError):
                    worker.kill()
                await worker.communicate()
    except (asyncio.TimeoutError, OSError, ValueError):
        return EMPTY


@dataclass
class Art:
    """Owned by one event loop. Each load supersedes all earlier requests."""

    track: str = ""
    jpeg: bytes = b""
    rgb: str = VIOLET
    _revision: int = field(default=0, init=False)

    def accept(self, track: str, data: bytes) -> bool:
        if track != self.track:
            return False
        self._revision += 1
        self.jpeg, self.rgb = prepare(data)
        return True

    async def load(self, track: str, mpris_url: str) -> bool:
        self._revision += 1
        revision = self._revision
        self.track = track
        self.jpeg, self.rgb = EMPTY
        result = await load_mpris(mpris_url)
        if revision != self._revision or track != self.track:
            return False
        self.jpeg, self.rgb = result
        return True


if __name__ == "__main__":
    jpeg, rgb = _convert(sys.stdin.buffer.read().decode())
    sys.stdout.buffer.write(rgb.encode("ascii") + jpeg)
