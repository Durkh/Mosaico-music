import json
from pathlib import Path

import pytest

from companion.wire import decode, encode

KEY = bytes(range(32))


def test_round_trip():
    packet = encode(KEY, 7, 1, 42, bytes(33))
    assert len(packet) == 74 and decode(KEY, packet) == (7, 1, 42, bytes(33))


def test_fixture():
    vector = json.loads((Path(__file__).parent / "fixtures/v1.json").read_text())
    args = (vector["session"], vector["seq"], vector["ms"], bytes(vector["levels"]))
    packet = bytes.fromhex(vector["packet_hex"])
    assert encode(bytes.fromhex(vector["key_hex"]), *args) == packet
    assert decode(KEY, packet) == args


def test_invalid():
    packet = encode(KEY, 7, 1, 42, bytes(33))
    for bad in (packet[:-1], packet + b'x', packet[:-1] + bytes([packet[-1] ^ 1]),
                b'\x02' + packet[1:]):
        with pytest.raises(ValueError):
            decode(KEY, bad)
    with pytest.raises(ValueError):
        decode(bytes(32), packet)
    for size in (32, 34):
        with pytest.raises(ValueError):
            encode(KEY, 7, 1, 42, bytes(size))
