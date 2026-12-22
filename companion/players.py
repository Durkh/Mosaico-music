"""Single asyncio loop owns the MPRIS session and displayed player."""

import asyncio
from dataclasses import dataclass
import time

from dbus_next import Message, MessageType, Variant
from dbus_next.aio import MessageBus

ROOT = "org.mpris.MediaPlayer2"
PLAYER = ROOT + ".Player"
PATH = "/org/mpris/MediaPlayer2"
DBUS = "org.freedesktop.DBus"
PROPERTIES = DBUS + ".Properties"
RESYNC_SECONDS = 5
CALL_TIMEOUT = 2
MAX_TEXT_BYTES = 1023
_CONTROL_SPACES = str.maketrans({i: " " for i in range(32)})


def _display_text(value):
    # Flatten controls so JSON escaping costs at most two bytes per byte.
    # Four display fields then use at most 8184 bytes of the 16 KiB frame.
    if not isinstance(value, str):
        return ""
    raw = value[:MAX_TEXT_BYTES].translate(_CONTROL_SPACES).encode("utf-8", "replace")
    return raw[:MAX_TEXT_BYTES].decode("utf-8", "ignore")


def _artists(values):
    if not isinstance(values, list):
        return ""
    names = []
    remaining = MAX_TEXT_BYTES
    for value in values:
        name = _display_text(value)
        names.append(name)
        remaining -= len(name.encode()) + 2
        if remaining <= 0:
            break
    return _display_text(", ".join(names))


def _now():
    return time.monotonic_ns() // 1_000_000


def _unwrap(value):
    if isinstance(value, Variant):
        return _unwrap(value.value)
    if isinstance(value, dict):
        return {key: _unwrap(item) for key, item in value.items()}
    return value


def _ms(us):
    return us // 1000 if isinstance(us, int) and us >= 0 else None


@dataclass
class _Session:
    owner: str
    props: dict
    started: int
    track: int
    position: int | None
    sampled: int
    duration: int | None = None

    def position_at(self, now_ms):
        position = self.position
        if position is not None and self.status == "playing":
            position += int(max(0, now_ms - self.sampled) * self.props.get("Rate", 1))
            return max(0, min(position, self.duration) if self.duration is not None else position)
        return position

    @property
    def status(self):
        return self.props.get("PlaybackStatus", "Stopped").lower()

    @property
    def metadata(self):
        return self.props.get("Metadata", {})

    @property
    def identity(self):
        return tuple(
            self.metadata.get(key)
            for key in ("mpris:trackid", "xesam:url", "xesam:title", "xesam:artist", "xesam:album")
        )

    def methods(self):
        if not self.props.get("CanControl"):
            return {}
        gates = {
            "previous": ("CanGoPrevious", "Previous"),
            "play_pause": ("CanPause" if self.status == "playing" else "CanPlay", "PlayPause"),
            "next": ("CanGoNext", "Next"),
        }
        return {action: method for action, (cap, method) in gates.items() if self.props.get(cap)}


class Players:
    def __init__(self, send=None):
        self._sessions = {}
        self._selection = None
        self._generation = self._revision = 0
        self._send = send
        self._bus = None

    def _select(self):
        def rank(name):
            session = self._sessions[name]
            return (
                session.status == "playing",
                session.status == "paused",
                session.status == "paused" and self._selection == (name, session.owner),
                session.started,
                name,
            )

        name = max(self._sessions, key=rank, default=None)
        selection = (name, self._sessions[name].owner) if name else None
        if selection != self._selection:
            self._selection = selection
            self._generation += 1

    @property
    def _current(self):
        return self._sessions[self._selection[0]] if self._selection else None

    def update(self, name, owner, props, now_ms):
        """Replace a full property sample, retaining play order across polls."""
        self._revision += 1
        old = self._sessions.get(name)
        item = _Session(owner, props, self._revision, self._revision, _ms(props.get("Position")), now_ms)
        item.duration = _ms(item.metadata.get("mpris:length")) or None
        if old and old.owner == owner:
            if item.status != "playing" or old.status == "playing":
                item.started = old.started
            if item.identity == old.identity:
                item.track = old.track
                # Firefox can poll as Position=0 without a length throughout playback.
                # A Seeked signal, including a real rewind to zero, updates the anchor directly.
                if item.status != "stopped" and old.status != "stopped":
                    zero_placeholder = item.position == 0 and (item.duration is None or old.props.get("Position") == 0)
                    if item.position is None or zero_placeholder:
                        previous = old.position_at(now_ms)
                        if previous is not None:
                            item.position = previous
                    if item.duration is None:
                        item.duration = old.duration
        self._sessions[name] = item
        self._select()

    def remove(self, name):
        self._sessions.pop(name, None)
        self._select()

    def seek(self, owner, position_us, now_ms):
        for item in self._sessions.values():
            if item.owner == owner:
                item.position, item.sampled = _ms(position_us), now_ms

    @property
    def art_url(self):
        return self._current.metadata.get("mpris:artUrl") if self._current else None

    def snapshot(self, now_ms: int) -> dict:
        item = self._current
        result = dict(
            type="snapshot",
            generation=self._generation,
            track="",
            player="System audio",
            status="stopped",
            title="System audio",
            artist="",
            album="",
            actions=[],
            position_ms=None,
            duration_ms=None,
        )
        if item:
            meta = item.metadata
            player = item.props.get("Identity") or self._selection[0].removeprefix(ROOT + ".")
            result.update(
                player=_display_text(player),
                track=str(item.track),
                status=item.status,
                title=_display_text(meta.get("xesam:title") or player),
                album=_display_text(meta.get("xesam:album")),
                artist=_artists(meta.get("xesam:artist")),
                actions=list(item.methods()),
                position_ms=item.position_at(now_ms),
                duration_ms=item.duration,
            )
        return result

    def _target(self, generation, action):
        item = self._current
        if item and generation == self._generation and isinstance(action, str):
            method = item.methods().get(action)
            if method:
                return item.owner, method

    def command(self, generation: int, action: str) -> bool:
        """Queue a command. Use dispatch for an acknowledged WSS request."""
        target = self._target(generation, action)
        if not target:
            return False
        if self._send:
            return self._send(*target) is not False
        if self._bus and self._bus.connected:
            asyncio.create_task(self.dispatch(generation, action))
            return True
        return False

    async def dispatch(self, generation, action):
        target = self._target(generation, action)
        if not target or not self._bus:
            return False
        owner, method = target
        return await self._call(owner, PLAYER, method) is not None

    async def _call(self, owner, interface, member, signature="", *body):
        message = Message(
            destination=owner,
            interface=interface,
            member=member,
            path="/org/freedesktop/DBus" if owner == DBUS else PATH,
            signature=signature,
            body=list(body),
        )
        try:
            reply = await asyncio.wait_for(self._bus.call(message), CALL_TIMEOUT)
        except (asyncio.TimeoutError, OSError, EOFError):
            return None
        if reply.message_type == MessageType.METHOD_RETURN:
            return reply.body

    async def watch(self):
        """Discover and observe desktop players until cancelled."""
        bus = self._bus = await MessageBus().connect()
        owners = {}
        pending = {}
        wake = asyncio.Event()

        def schedule(name):
            pending[name] = None
            wake.set()

        def signal(msg):
            if msg.message_type != MessageType.SIGNAL:
                return
            if msg.sender == DBUS and msg.member == "NameOwnerChanged":
                name, _, owner = msg.body
                if name.startswith(ROOT + "."):
                    self.remove(name)
                    owners[name] = owner
                    schedule(name)
            elif msg.path == PATH:
                if msg.interface == PLAYER and msg.member == "Seeked":
                    self.seek(msg.sender, msg.body[0], _now())
                elif msg.interface == PROPERTIES and msg.member == "PropertiesChanged" and msg.signature == "sa{sv}as":
                    interface, changes, _ = msg.body
                    for name, owner in owners.items():
                        if owner != msg.sender:
                            continue
                        # Coalesce full samples only. A rapid pause and resume
                        # can leave GetAll unchanged while switching players.
                        item = self._sessions.get(name)
                        if item and interface == PLAYER and "PlaybackStatus" in changes:
                            status = _unwrap(changes["PlaybackStatus"])
                            if status in ("Playing", "Paused", "Stopped") and status.lower() != item.status:
                                props = dict(item.props, PlaybackStatus=status)
                                # The previous sample's position predates this transition.
                                props.pop("Position", None)
                                self.update(name, owner, props, _now())
                        schedule(name)

        bus.add_message_handler(signal)
        try:
            for rule in (
                f"sender='{DBUS}',member='NameOwnerChanged',arg0namespace='{ROOT}'",
                f"path='{PATH}',interface='{PROPERTIES}',member='PropertiesChanged'",
                f"path='{PATH}',interface='{PLAYER}',member='Seeked'",
            ):
                if await self._call(DBUS, DBUS, "AddMatch", "s", "type='signal'," + rule) is None:
                    raise RuntimeError("MPRIS subscription failed")
            names = await self._call(DBUS, DBUS, "ListNames")
            if names is None:
                raise RuntimeError("MPRIS discovery failed")
            for name in names[0]:
                if name.startswith(ROOT + "."):
                    found = await self._call(DBUS, DBUS, "GetNameOwner", "s", name)
                    if found:
                        owners.setdefault(name, found[0])
                        schedule(name)
            deadline = time.monotonic() + RESYNC_SECONDS
            while bus.connected:
                if time.monotonic() >= deadline:
                    for name in owners:
                        schedule(name)
                    deadline = time.monotonic() + RESYNC_SECONDS
                if not pending:
                    wake.clear()
                    try:
                        await asyncio.wait_for(wake.wait(), deadline - time.monotonic())
                    except asyncio.TimeoutError:
                        pass
                    continue
                name = next(iter(pending))
                del pending[name]
                owner = owners[name]
                if not owner:
                    del owners[name]
                    continue
                identity = await self._call(owner, PROPERTIES, "Get", "ss", ROOT, "Identity")
                sample = await self._call(owner, PROPERTIES, "GetAll", "s", PLAYER)
                if owners[name] == owner and name not in pending:
                    if sample:
                        props = _unwrap(sample[0])
                        if identity:
                            props["Identity"] = _unwrap(identity[0])
                        self.update(name, owner, props, _now())
                    else:
                        self.remove(name)
        finally:
            bus.remove_message_handler(signal)
            bus.disconnect()
            self._bus = None
            self._sessions.clear()
            self._select()
