# Linux music remote

Run as your desktop user with Python 3.10+, a D-Bus session, WirePlumber
(`wpctl`) and PipeWire (`pw-cat`). The service follows MPRIS players and
measures the default output monitor. Audio stays on the computer. Without
a player the display shows system audio. Missing capture leaves controls usable.

From the application root, replace the example address with the computer's
private LAN IPv4 address on the board's trusted network.

```sh
venv="$HOME/.local/share/music-remote/venv"
python3 -m venv "$venv"
"$venv/bin/python" -m pip install .
mkdir -p ~/.config/systemd/user
printf 'MUSIC_REMOTE_HOST=192.168.1.10\n' > ~/.config/music-remote.env
install -m 644 packaging/music-remote.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now music-remote.service
journalctl --user -u music-remote.service -n 20
```

The unit starts with graphical-session.target. For foreground operation stop
the unit first and run `"$venv/bin/python" -m companion run --host 192.168.1.10`.
Without a host setting it binds loopback. Allow TCP 8765 from the board and
mDNS UDP 5353 on that interface. Levels go to the board's negotiated UDP
port. Enter the computer address manually if discovery fails. Update the
environment file and restart the unit if the address changes.

## Pair one board

Run `"$venv/bin/python" -m companion pair` to display the certificate SHA-256.
With no pending board this prints instructions and exits with status 1.
Compare the full fingerprint on the board before confirming there. Within
90 seconds run `"$venv/bin/python" -m companion pair --board-ip 192.168.1.20`,
replacing the example with the board IPv4 address verified independently
from live Vibe Mode network information or the router's current DHCP lease
for the board MAC. The optional flag refuses a different peer before prompting.
Without it, check the displayed IP manually. Type `yes` only if both the IP
and full TLS fingerprint match. Verify a live track or system levels.

Run `"$venv/bin/python" -m companion revoke` while the service is active to
disconnect the board and forget its token. Clear pairing on the board before
pairing again. The private directory `${XDG_STATE_HOME:-$HOME/.local/state}/music-remote`
holds the local control socket, certificate, key and pairing state. Keep it
owner-only. Stopping the service preserves the pairing.

Stop foreground operation with Ctrl+C or disable the user service with
`systemctl --user disable --now music-remote.service`. After a code update
repeat the pip install and run `systemctl --user restart music-remote.service`.
