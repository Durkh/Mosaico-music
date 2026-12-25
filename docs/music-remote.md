# Using the wireless music remote on Linux

The Mosaico is already paired with this computer. The companion starts when
you sign in to the Linux desktop. Keep the computer awake and both devices on
the same trusted network. The computer can use Ethernet while the board uses
Wi-Fi. USB is unnecessary for everyday use.

## Play music

1. Start a song in Spotify, YouTube Music in a browser, or a local player
   such as VLC. Sound stays on the computer's selected speakers or headphones.
2. Wake or power on the Mosaico. Wait for the song title to appear. If it
   stays on **Reconnecting**, follow [Connect manually](#connect-manually).
3. Tap the screen to reveal previous, play/pause and next. Tap the desired
   button. Tap outside the buttons or wait 3.5 seconds to hide them.
4. Swipe left to cycle through **Now Playing → Spectrum → Stereo VU → Now
   Playing**. Swipe right to go back. The controls work on every screen.

The top dial shows the song title and the bottom dial shows the album.
Long titles scroll. The light follows the cover color and falls back to
violet. The meters react to the entire default audio output, including
notifications. No microphone is used.

Some browser sessions report a zero playback position even while music is
playing. In that case the companion estimates elapsed time from when it
first observed playback, excluding pauses. It resynchronizes when the player
reports a position or seek. If the player temporarily omits the length, the
remote keeps the last known length for that track. Without a known length
it shows elapsed time alone, since there is no reliable percentage to display.

The remote follows the most recently started or resumed MPRIS player.
If it picks the wrong one, pause other players and resume the intended one.
Dim buttons mean the player hasn't made that command available. Browsers
may expose only play/pause. **System audio** means no compatible player is
reporting a track. The visualizers can still work.

## Connect manually

These addresses worked at installation. Your router can change them.

| Device | IPv4 address | Where to use it |
| --- | --- | --- |
| Linux computer | `192.168.0.190` | Enter on the Mosaico |
| Mosaico | `192.168.0.211` | Verify on the computer when pairing |

Hold the screen for two seconds, tap **Address**, enter the **computer**
address and tap **Connect**. Use **<** to delete digits. Clearing the field
until it reads **Automatic** restores discovery. A manual address lasts
until the board reboots. The pairing itself survives a reboot.

To check which address the companion uses, open a Linux terminal and run

```sh
cat ~/.config/music-remote.env
systemctl --user is-active music-remote.service
ss -nt 'sport = :8765'
```

Expect `active`. A row marked `ESTAB` with the board's IP means it is
connected. If there is no row, check the board's current IP in your router's
device list. Use that IP in the following command.

```sh
ip -4 route get 192.168.0.211
```

Look for the address after `src`. This is especially useful when Linux has
both Wi-Fi and Ethernet. If the companion is bound to an old address, edit
`~/.config/music-remote.env` so its single line reads
`MUSIC_REMOTE_HOST=192.168.0.190`, substituting the current `src` address.
Then run the following and enter that address on the Mosaico.

```sh
systemctl --user restart music-remote.service
```

If your router supports DHCP reservations, reserving both addresses reduces
the chance of having to repeat this after a reboot.

## Pair again or change computers

Skip this section for ordinary reconnects. Pairing is one board per host.
If replacing an existing pairing, run the following on the old computer
while the service is running, then hold the board screen for two seconds
and choose **Forget → Forget**. If the old host is unavailable, forget it on
the board and revoke on the old host when possible.

```sh
"$HOME/.local/share/music-remote/venv/bin/python" -m companion revoke
```

1. On the new computer, install the companion if needed using the
   [Linux installation instructions](../projects/music_remote/companion/README.md).
   Run all commands as your desktop user. Connect the board to the new
   computer's address using the steps above.
2. Run this command to display the computer's certificate fingerprint.
   **No pending request** is expected before tapping the board.

   ```sh
   "$HOME/.local/share/music-remote/venv/bin/python" -m companion pair
   ```

3. Read both lines on the Mosaico as one 64-character fingerprint. Only
   tap **Pin matches** if every character matches the terminal output.
4. Within 90 seconds, run the following with the **board's** current IP
   verified independently in your router's device list. Check the IP and
   fingerprint again and enter `yes` at the prompt. If either differs, stop.

   ```sh
   "$HOME/.local/share/music-remote/venv/bin/python" -m companion pair --board-ip 192.168.0.211
   ```

5. Start a song. Check that the title changes and the spectrum moves.
   If approval timed out, wait for the fingerprint to reappear and repeat
   the comparison and approval.

Keep the computer's private pairing directory
`~/.local/state/music-remote/` private. The board stores its token in
application NVS. This build does not encrypt NVS at rest. Revoke the
pairing if the board is lost.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Computer not found | Try manual connection. Guest Wi-Fi can isolate devices. Allow TCP 8765 from the board and mDNS UDP 5353 on the trusted LAN. |
| Check Wi-Fi in Vibe Mode | Configure Wi-Fi in [Vibe Mode](vibe-settings.md) and start the app again. |
| Audio unavailable or frozen meters | Check the default output with `wpctl status`. Confirm `pw-cat` and `wpctl` are installed. Check firewall rules for UDP from the computer to the board. |
| Missing artwork, time or controls | Try a different player. Each player chooses which metadata and commands to expose. |
| Service fails after login | Check the configured address, then inspect the service log below. |

```sh
journalctl --user -u music-remote.service -n 40 --no-pager
```

To stop the companion and disable automatic startup, run
`systemctl --user disable --now music-remote.service`. To start it now and
restore automatic startup, run `systemctl --user enable --now music-remote.service`.

To remove the application, follow [Uninstalling the Linux music companion](music-remote-uninstall.md).
