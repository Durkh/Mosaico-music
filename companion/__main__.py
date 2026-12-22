"""Desktop service and local pairing console."""

import argparse
import asyncio
import fcntl
from ipaddress import IPv4Address
import os
from pathlib import Path
import signal
import sys

from .art import Art
from .audio import monitor
from .players import Players
from .session import Pairing, serve

RETRY_SECONDS = 5


async def _handle(pairing, reader, writer):
    try:
        command = await asyncio.wait_for(reader.readline(), 5)
        if command == b"revoke\n":
            await pairing.revoke()
            writer.write(b"Revoked\n")
        elif command == b"pair\n":
            peer = pairing.pending
            decision = pairing._decision
            writer.write(f"Certificate SHA-256 {pairing.fingerprint}\n".encode())
            writer.write(f"{peer or ''}\n".encode())
            await writer.drain()
            if peer and await asyncio.wait_for(reader.readline(), 90) == b"yes\n":
                # A replacement request can arrive from the same IP during confirmation.
                approved = pairing._decision is decision and await pairing.approve()
                writer.write(b"Approved\n" if approved else b"Expired\n")
        await writer.drain()
    except (ConnectionError, asyncio.TimeoutError, ValueError):
        pass
    finally:
        writer.close()


async def control(path, command, confirm=input, *, board_ip=None):
    reader, writer = await asyncio.open_unix_connection(path)
    try:
        writer.write((command + "\n").encode())
        if command == "pair":
            print((await reader.readline()).decode().strip())
            peer = (await reader.readline()).decode().strip()
            if not peer:
                print("No pending request. Confirm on the board and run pair again.")
                return False
            if board_ip is not None and peer != str(board_ip):
                print(f"Expected board IP {board_ip}, received {peer}. Approval refused.")
                return False
            if confirm(f"Check fingerprint and board IP {peer}. Type yes to approve > ") != "yes":
                return False
            writer.write(b"yes\n")
        result = (await reader.readline()).decode().strip()
        print(result or "Control connection closed")
        return result in ("Approved", "Revoked")
    finally:
        writer.close()
        await writer.wait_closed()


async def _watch(players):
    while True:
        try:
            await players.watch()
        except (OSError, EOFError, RuntimeError) as error:
            print(f"MPRIS unavailable ({error})", file=sys.stderr)
        await asyncio.sleep(RETRY_SECONDS)


async def run(path, players, frames, art, *, pairing, **options):
    server = await asyncio.start_unix_server(lambda r, w: _handle(pairing, r, w), path, limit=64)
    async with server:
        watch = asyncio.create_task(_watch(players))
        try:
            path.chmod(0o600)
            await serve(players, frames, art, pairing=pairing, **options)
        finally:
            watch.cancel()
            await asyncio.gather(watch, return_exceptions=True)
            path.unlink(missing_ok=True)


async def _main(args):
    state = Path(os.getenv("XDG_STATE_HOME") or Path.home() / ".local/state") / "music-remote"
    path = state / "control"
    if args.command != "run":
        return 0 if await control(path, args.command, board_ip=getattr(args, "board_ip", None)) else 1
    state.mkdir(mode=0o700, parents=True, exist_ok=True)
    if state.stat().st_mode & 0o077:
        raise PermissionError("State directory must be private")
    with (state / "lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        loop = asyncio.get_running_loop()
        for sig in (signal.SIGTERM, signal.SIGINT):
            loop.add_signal_handler(sig, asyncio.current_task().cancel)
        await run(path, Players(), monitor(), Art(), pairing=Pairing(state), host=args.host)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest="command", required=True)
    run_parser = commands.add_parser("run")
    run_parser.add_argument("--host", default=os.getenv("MUSIC_REMOTE_HOST", "127.0.0.1"))
    commands.add_parser("pair").add_argument("--board-ip", type=IPv4Address, help="Require this peer IPv4 address")
    commands.add_parser("revoke")
    try:
        return asyncio.run(_main(parser.parse_args()))
    except (KeyboardInterrupt, asyncio.CancelledError):
        return 0
    except (OSError, ValueError, EOFError) as error:
        print(f"music-remote {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
