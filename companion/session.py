"""One desktop event loop owns local approvals and the active remote."""

import asyncio
import base64
import json
import secrets
import socket
import ssl
import time
from contextlib import nullcontext
from datetime import datetime, timedelta, timezone
from ipaddress import IPv4Address
from pathlib import Path
from tempfile import NamedTemporaryFile

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from websockets.asyncio.server import serve as listen
from websockets.exceptions import ConnectionClosed

from .discovery import announce
from .wire import LEVEL_COUNT, VERSION, encode

CHUNK = 8192
MAX_IMAGE = 131072
PAIR_TIMEOUT = 90
AUDIO_TTL_MS = 250
POSITION_SYNC_MS = 5000
SEEK_THRESHOLD_MS = 250
DEFAULT_RGB = "#8800ff"


def _store(path, data):
    with NamedTemporaryFile(dir=path.parent, delete=False) as f:
        f.write(data)
    Path(f.name).replace(path)


def _identity(directory):
    cert, key = directory / "cert.pem", directory / "key.pem"
    if not cert.exists():
        private = ec.generate_private_key(ec.SECP256R1())
        name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "Music Remote")])
        now = datetime.now(timezone.utc)
        signed = (
            x509.CertificateBuilder()
            .subject_name(name)
            .issuer_name(name)
            .public_key(private.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now - timedelta(days=1))
            .not_valid_after(now + timedelta(days=3650))
            .sign(private, hashes.SHA256())
        )
        _store(
            key,
            private.private_bytes(
                serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()
            ),
        )
        _store(cert, signed.public_bytes(serialization.Encoding.PEM))
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    fingerprint = x509.load_pem_x509_certificate(cert.read_bytes()).fingerprint(hashes.SHA256())
    return context, fingerprint.hex()


class Pairing:
    """Local control and WSS share this object. Approval applies only to a waiting peer."""

    def __init__(self, directory: Path):
        directory.mkdir(mode=0o700, parents=True, exist_ok=True)
        if directory.stat().st_mode & 0o077:
            raise PermissionError("Pairing directory must be private")
        self.context, self.fingerprint = _identity(directory)
        self._path = directory / "token"
        self._token = self._path.read_text() if self._path.exists() else None
        self.pending = self._decision = self.active = None
        self._epoch = 0

    async def approve(self):
        if self._decision is None or self._decision.done():
            return False
        self._decision.set_result(True)
        return True

    async def revoke(self):
        self._epoch += 1
        self._path.unlink(missing_ok=True)
        self._token = None
        if self._decision and not self._decision.done():
            self._decision.set_result(False)
        if self.active:
            await self.active.close(1008)

    async def authenticate(self, ws, hello):
        if self._token is not None:
            token = hello.get("token")
            if not isinstance(token, str) or not secrets.compare_digest(token.encode(), self._token.encode()):
                raise ValueError
            return {}
        if hello.get("pin") != self.fingerprint or self.pending is not None or "token" in hello:
            raise ValueError
        epoch = self._epoch
        self.pending = ws.remote_address[0]
        self._decision = asyncio.get_running_loop().create_future()
        closed = asyncio.create_task(ws.wait_closed())
        try:
            done, _ = await asyncio.wait(
                [closed, self._decision], timeout=PAIR_TIMEOUT, return_when=asyncio.FIRST_COMPLETED
            )
            if epoch != self._epoch or closed in done or self._decision not in done or not self._decision.result():
                raise ValueError
            token = secrets.token_hex(32)
            _store(self._path, token.encode())
            self._token = token
            return {"token": token}
        finally:
            closed.cancel()
            self.pending = self._decision = None


def _now():
    return time.monotonic_ns() // 1_000_000


def _parse(raw):
    if not isinstance(raw, str):
        raise ValueError
    obj = json.loads(raw)
    if not isinstance(obj, dict):
        raise ValueError
    return obj


async def _send(ws, **obj):
    await ws.send(json.dumps(obj, ensure_ascii=False, separators=(",", ":")))


async def _commands(ws, pairing, players, idle):
    last = -1
    async for raw in ws:
        if ws is not pairing.active:
            return
        msg = _parse(raw)
        if msg.get("type") == "revoke":
            await pairing.revoke()
            return
        ident = msg.get("id")
        if msg.get("type") != "command" or type(ident) is not int:
            raise ValueError
        snap = players.snapshot(_now())
        ok = False
        idle.clear()
        if (
            ident > last
            and type(msg.get("generation")) is int
            and msg["generation"] == snap["generation"]
            and msg.get("track") == snap["track"]
            and msg.get("action") in snap["actions"]
        ):
            ok = await players.dispatch(snap["generation"], msg["action"])
        last = max(last, ident)
        await _send(ws, type="ack", id=ident, ok=bool(ok))
        idle.set()


def _fresh(sample):
    return sample is not None and _now() - sample[0] <= AUDIO_TTL_MS


def _snapshot_due(previous, current, elapsed):
    if previous is None:
        return True
    position = current["position_ms"]
    if previous["status"] != "playing" or previous["position_ms"] is None or position is None:
        return previous != current
    if dict(previous, position_ms=position) != current:
        return True
    expected = previous["position_ms"] + elapsed
    if previous["duration_ms"] is not None:
        expected = min(expected, previous["duration_ms"])
    return elapsed >= POSITION_SYNC_MS or abs(position - expected) > SEEK_THRESHOLD_MS


async def _updates(ws, players, art, latest, idle):
    last_sent = 0
    previous = identity = loading = None
    try:
        while True:
            await idle.wait()
            now = _now()
            snap = players.snapshot(now)
            current = snap["generation"], snap["track"], players.art_url
            if identity != current:
                if loading:
                    loading.cancel()
                    await asyncio.gather(loading, return_exceptions=True)
                identity = current
                offset = 0
                loading = asyncio.create_task(art.load(current[1], current[2] or ""))
            ready = loading.done() and loading.result()
            snap.update(audio_available=_fresh(latest[0]), rgb=art.rgb if ready else DEFAULT_RGB)
            if _snapshot_due(previous, snap, now - last_sent):
                await _send(ws, **snap)
                previous = snap
                last_sent = now
            if ready and offset < len(art.jpeg) <= MAX_IMAGE and idle.is_set():
                chunk = art.jpeg[offset : offset + CHUNK]
                await _send(
                    ws,
                    type="art",
                    generation=current[0],
                    track=current[1],
                    total=len(art.jpeg),
                    offset=offset,
                    data=base64.b64encode(chunk).decode(),
                )
                offset += len(chunk)
                await asyncio.sleep(0.01)
            else:
                await asyncio.sleep(0.1)
    finally:
        if loading:
            loading.cancel()
            await asyncio.gather(loading, return_exceptions=True)


async def _capture(frames, latest):
    try:
        async for data in frames:
            latest[0] = (_now(), data) if len(data) == LEVEL_COUNT else None
    finally:
        latest[0] = None


async def _audio(host, peer, latest, session, key):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        udp.bind((host, 0))
        udp.setblocking(False)
        sent = None
        seq = 0
        while True:
            sample = latest[0]
            if sample is not sent and _fresh(sample):
                sent = sample
                seq += 1
                try:
                    udp.sendto(encode(key, session, seq, *sample), peer)
                except OSError:
                    pass  # Never retry a disposable sample.
            await asyncio.sleep(1 / 60)


async def _race(*jobs):
    tasks = [asyncio.create_task(job) for job in jobs]
    try:
        done, _ = await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
        for task in done:
            task.result()
    finally:
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)


async def serve(players, frames, art, *, pairing, host, port=8765, advertise=True, ready=None):
    """Bind one local IPv4 address. Cancel the coroutine to shut down."""
    addr = IPv4Address(host)
    if addr.is_unspecified or addr.is_multicast or not (addr.is_private or addr.is_link_local):
        raise ValueError("Select a local unicast LAN address")
    latest = [None]
    lock = asyncio.Lock()
    admission = asyncio.Lock()

    async def handle(ws):
        try:
            # The board compares the displayed fingerprint before sending hello.
            hello = _parse(await asyncio.wait_for(ws.recv(), PAIR_TIMEOUT))
            udp_port = hello.get("udp_port")
            if (
                hello.get("type") != "hello"
                or type(hello.get("version")) is not int
                or hello["version"] != VERSION
                or type(udp_port) is not int
                or not 1 <= udp_port <= 65535
                or "udp_host" in hello
            ):
                raise ValueError
            issued = await pairing.authenticate(ws, hello)
            epoch = pairing._epoch
            async with admission:
                if pairing.active:
                    await pairing.active.close(1000)
                await lock.acquire()
                if epoch != pairing._epoch:
                    lock.release()
                    raise ValueError
                pairing.active = ws
            try:
                session, key = secrets.randbits(64), secrets.token_bytes(32)
                await _send(ws, type="welcome", session=str(session), key_hex=key.hex(), **issued)
                idle = asyncio.Event()
                idle.set()
                await _race(
                    _commands(ws, pairing, players, idle),
                    _updates(ws, players, art, latest, idle),
                    _audio(host, (ws.remote_address[0], udp_port), latest, session, key),
                )
            finally:
                lock.release()
        except (ValueError, asyncio.TimeoutError, RecursionError):
            await ws.close(1008)
        except ConnectionClosed:
            pass
        finally:
            if pairing.active is ws:
                pairing.active = None

    async with listen(
        handle, host, port, ssl=pairing.context, compression=None, max_size=2048, close_timeout=2, origins=[None]
    ) as server:
        bound = server.sockets[0].getsockname()[1]
        async with announce(host, bound) if advertise else nullcontext():
            if ready:
                ready.set_result(bound)
            await _capture(frames, latest)
            await asyncio.Future()
