import json

from companion.players import Players


def state(status="Playing", **props):
    return dict(PlaybackStatus=status, CanControl=True, CanGoNext=True, **props)


def test_restart():
    calls = []
    players = Players(lambda *args: calls.append(args))
    players.update("app", ":1", state(), 0)
    old_generation = players.snapshot(0)["generation"]
    players.update("app", ":2", state(), 1)
    assert not players.command(old_generation, "next") and calls == []
    generation = players.snapshot(1)["generation"]
    assert players.command(generation, "next")
    assert calls == [(":2", "Next")]


def test_selection():
    players = Players()
    players.update("a", ":1", state(), 0)
    players.update("b", ":2", state(), 1)
    players.update("a", ":1", state(), 2)
    assert players.snapshot(2)["player"] == "b"
    players.update("a", ":1", state("Paused"), 3)
    players.update("a", ":1", state(), 4)
    assert players.snapshot(4)["player"] == "a"
    players.update("a", ":1", state("Paused"), 5)
    assert players.snapshot(5)["player"] == "b"
    players.update("b", ":2", state("Paused"), 6)
    assert players.snapshot(6)["player"] == "b"
    players.remove("b")
    assert players.snapshot(6)["player"] == "a"
    players.remove("a")
    snap = players.snapshot(7)
    assert snap["player"] == "System audio" and snap["actions"] == []


def test_metadata_and_controls():
    players = Players()
    players.update("app", ":1", state(CanPlay=True), 0)
    snap = players.snapshot(0)
    assert snap["position_ms"] is snap["duration_ms"] is None
    assert snap["title"] == "app" and snap["album"] == ""
    assert snap["actions"] == ["next"]
    assert not players.command(snap["generation"], "previous")
    metadata = {"xesam:title": "歌" * 300, "xesam:artist": ["A", "B"], "xesam:album": "Disc", "mpris:length": 5000000}
    players.update(
        "app", ":1", state("Paused", CanPlay=True, CanGoPrevious=True, Metadata=metadata, Position=1000000), 1
    )
    new = players.snapshot(500)
    assert new["track"] != snap["track"]
    assert new["title"] == "歌" * 300 and new["artist"] == "A, B" and new["album"] == "Disc"
    assert new["position_ms"] == 1000 and new["duration_ms"] == 5000
    assert new["actions"] == ["previous", "play_pause", "next"]
    players.update("app", ":1", {"CanControl": False, "CanPlay": True}, 501)
    assert players.snapshot(501)["actions"] == []


def test_seek():
    players = Players()
    players.update("app", ":1", state(Position=1000000), 100)
    assert players.snapshot(200)["position_ms"] == 1100
    players.seek(":1", 3000000, 200)
    assert players.snapshot(300)["position_ms"] == 3100


def test_firefox_zero_polls_pause_resume_and_seek():
    players = Players()
    playing = state(Position=0, Metadata={"xesam:title": "Live"})
    for ms in (0, 5000, 10000):
        players.update("browser", ":1", playing, ms)
        assert players.snapshot(ms)["position_ms"] == ms
        assert players.snapshot(ms)["duration_ms"] is None
    players.update("browser", ":1", dict(playing, PlaybackStatus="Paused"), 12000)
    assert players.snapshot(18000)["position_ms"] == 12000
    players.update("browser", ":1", playing, 18000)
    assert players.snapshot(19000)["position_ms"] == 13000
    players.seek(":1", 0, 19000)
    players.update("browser", ":1", playing, 24000)
    assert players.snapshot(24000)["position_ms"] == 5000


def test_timing_survives_incomplete_samples_only_for_current_track():
    players = Players()
    metadata = {"xesam:title": "A"}
    players.update("browser", ":1", state(Position=8000000, Metadata={**metadata, "mpris:length": 60000000}), 0)
    players.update("browser", ":1", state(Metadata=metadata), 1000)
    players.update("browser", ":1", state(Position=0, Metadata=metadata), 5000)
    snap = players.snapshot(5000)
    assert (snap["position_ms"], snap["duration_ms"]) == (13000, 60000)
    players.update("browser", ":1", state(Position=2000000, Metadata=metadata), 6000)
    assert players.snapshot(6000)["position_ms"] == 2000
    players.update("browser", ":1", state(Position=0, Metadata={"xesam:title": "B"}), 7000)
    snap = players.snapshot(7000)
    assert (snap["position_ms"], snap["duration_ms"]) == (0, None)


def test_private_bus():
    import subprocess
    import sys

    subprocess.run(
        [
            "dbus-run-session",
            "--",
            sys.executable,
            "-c",
            "import runpy, asyncio; asyncio.run(runpy.run_path('tests/test_players.py')['_exercise']())",
        ],
        check=True,
        timeout=10,
    )


async def _exercise():
    import asyncio
    import contextlib
    from dbus_next import Message, Variant
    from dbus_next.aio import MessageBus
    from companion import players as module

    module.RESYNC_SECONDS = 0.3
    endpoint = await MessageBus().connect()
    players = Players()
    watch = asyncio.create_task(players.watch())
    name = module.ROOT + ".test"
    props = {
        "Position": Variant("x", 1000000),
        "CanGoNext": Variant("b", True),
        "CanControl": Variant("b", True),
        "PlaybackStatus": Variant("s", "Paused"),
    }

    def handle(msg):
        if msg.member == "Get":
            return Message.new_method_return(msg, "v", [Variant("s", "Example")])
        if msg.member == "GetAll":
            return Message.new_method_return(msg, "a{sv}", [props])
        if msg.member == "Next":
            return Message.new_method_return(msg)

    async def expect(field, value):
        for _ in range(150):
            if players.snapshot(0)[field] == value:
                return
            await asyncio.sleep(0.01)
        raise AssertionError(players.snapshot(0))

    endpoint.add_message_handler(handle)
    try:
        await endpoint.request_name(name)
        await expect("player", "Example")
        generation = players.snapshot(0)["generation"]
        assert await players.dispatch(generation, "next")
        await endpoint.send(Message.new_signal(module.PATH, module.PLAYER, "Seeked", "x", [2000000]))
        await expect("position_ms", 2000)
        props["Position"] = Variant("x", 3000000)
        await expect("position_ms", 3000)
        props["CanControl"] = Variant("b", False)
        await endpoint.send(
            Message.new_signal(
                module.PATH, module.PROPERTIES, "PropertiesChanged", "sa{sv}as", [module.PLAYER, props, []]
            )
        )
        await expect("actions", [])
        await endpoint.release_name(name)
        await expect("player", "System audio")
        await endpoint.request_name(name)
        await expect("player", "Example")
        assert players.snapshot(0)["generation"] != generation
        props["PlaybackStatus"] = Variant("s", "Playing")
        await expect("status", "playing")

        other = await MessageBus().connect()

        def second_player(msg):
            if msg.member == "Get":
                return Message.new_method_return(msg, "v", [Variant("s", "Other")])
            return handle(msg)

        other.add_message_handler(second_player)
        try:
            await other.request_name(name + "2")
            await expect("player", "Other")
            # GetAll always sees Playing, even between these two signals.
            for status in ("Paused", "Playing"):
                await endpoint.send(
                    Message.new_signal(
                        module.PATH,
                        module.PROPERTIES,
                        "PropertiesChanged",
                        "sa{sv}as",
                        [module.PLAYER, {"PlaybackStatus": Variant("s", status)}, []],
                    )
                )
            await expect("player", "Example")
        finally:
            other.disconnect()
    finally:
        watch.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await watch
        endpoint.disconnect()


def test_snapshot_text_limits():
    players = Players()
    escaped = '"\\\x01' * 2000
    meta = {"xesam:title": "🎵" * 500, "xesam:album": escaped, "xesam:artist": [escaped] * 100}
    players.update("app", ":1", state(Identity=escaped, Metadata=meta), 0)
    snap = players.snapshot(0)
    assert snap["title"] == "🎵" * 255
    for key in ("album", "artist", "player"):
        assert snap[key] == '"\\ ' * 341
    snap.update(audio_available=True, rgb="#123456")
    assert len(json.dumps(snap, ensure_ascii=False).encode()) <= 16 * 1024
