"""Announce only on the IPv4 interface selected for WSS."""
from contextlib import asynccontextmanager
import socket

from zeroconf import IPVersion, ServiceInfo
from zeroconf.asyncio import AsyncZeroconf

SERVICE = "_mosaico-music._tcp.local."


@asynccontextmanager
async def announce(host, port):
    name = socket.gethostname().split(".")[0]
    service = ServiceInfo(SERVICE, f"{name}.{SERVICE}", port=port,
                          parsed_addresses=[host], server=f"{name}.local.")
    zc = AsyncZeroconf(interfaces=[host], ip_version=IPVersion.V4Only)
    try:
        await zc.async_register_service(service)
        yield
    finally:
        try:
            await zc.async_unregister_service(service)
        finally:
            await zc.async_close()
