# ESP-Mosaico music remote

Control a Linux desktop player and see the default audio output on the board.
Swipe horizontally between Now Playing, spectrum and stereo VU. Tap to show
transport controls. Tap an enabled button to send a command. The overlay
closes after 3.5 seconds of inactivity.

## Connect one computer

1. Set up Wi-Fi in Vibe Mode. Keep the board and Linux computer on the same
   trusted network. Follow the workspace [update guide](../../docs/mosaico-cli.md#select-an-update-method)
   when installing the app, including its GSP resources.
2. Follow the [companion setup](companion/README.md) to install the Python
   service and bind it to the computer's LAN IPv4 address. The default loopback
   address only works for local tests.
3. The board discovers the service via mDNS. If discovery fails, hold the
   screen for two seconds, select **Address**, enter the computer's IPv4
   address and select **Connect**. Clear the field with **<** until it reads
   **Automatic** and select **Connect** to restore discovery.
4. Run the following in the Linux desktop session. The first invocation can
   exit with status 1 after showing the fingerprint if approval is still
   pending on the board.

   ```sh
   python="$HOME/.local/share/music-remote/venv/bin/python"
   "$python" -m companion pair
   ```

   Compare the complete SHA-256 fingerprint across both lines on the board.
   Only if it matches, tap **Pin matches**. Run the pair command again within
   90 seconds, verify the board IP and type `yes`. Start playback to check
   the displayed title and meter response.

To unpair, run `"$python" -m companion revoke` with the service running.
Hold the board screen for two seconds, tap **Forget** and confirm **Forget**.
Clear both ends before pairing again.

## Playback limits

MPRIS determines which metadata and commands are available. Without a player
the board shows System audio with controls disabled. The meters include other
applications and notifications on the same output. Only levels travel over UDP.
If capture fails, playback controls can still work.

## Host checks

From this directory in a Python 3.10+ environment with a C compiler and local
socket access, run

```sh
python -m pip install '.[test]'
python -m pytest -q tests/test_acceptance.py
```

The timeline connects the Linux service to the [native model](components/app_remote/README.md)
over loopback using a Python transport adapter. It simulates player events,
cover loading, level samples, packet loss and touch. It checks a single skip,
cancellation of the previous cover, meter decay and fresh state after reconnect.
The stale count covers snapshot titles and art messages at the model boundary.
It does not measure rendered frames, Wi-Fi behavior or actual player support.

For an interactive preview from the workspace root, run

```sh
python mosaico.py project sim --project projects/music_remote --interactive
```

See the [quality guide](tools/quality/README.md) for project checks.
