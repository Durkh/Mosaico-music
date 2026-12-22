"""Music remote v1 audio datagrams. Session and freshness checks belong to the receiver."""

import hmac
import struct

VERSION = 1
LEVEL_COUNT = 33
_BODY = struct.Struct(f"!BQQQ{LEVEL_COUNT}s")
_TAG_SIZE = 16
PACKET_SIZE = _BODY.size + _TAG_SIZE


def _tag(key: bytes, body: bytes) -> bytes:
    return hmac.digest(key, body, "sha256")[:_TAG_SIZE]


def encode(key: bytes, session: int, seq: int, ms: int, levels: bytes) -> bytes:
    if len(levels) != LEVEL_COUNT:
        raise ValueError("expected 31 bands and two RMS levels")
    body = _BODY.pack(VERSION, session, seq, ms, levels)
    return body + _tag(key, body)


def decode(key: bytes, packet: bytes) -> tuple[int, int, int, bytes]:
    if len(packet) != PACKET_SIZE:
        raise ValueError("invalid datagram size")
    body = packet[:-_TAG_SIZE]
    if not hmac.compare_digest(packet[-_TAG_SIZE:], _tag(key, body)):
        raise ValueError("invalid datagram tag")
    version, session, seq, ms, levels = _BODY.unpack(body)
    if version != VERSION:
        raise ValueError("unsupported datagram version")
    return session, seq, ms, levels
