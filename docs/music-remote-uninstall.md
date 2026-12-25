# Uninstalling the Linux music companion

Run these commands in a terminal as the desktop user who installed the
companion. No `sudo` is needed. They leave the Mosaico firmware, music files,
project source, system Python and PipeWire untouched.

## Stop it temporarily

To stop the companion and prevent it from starting at login, run

```sh
systemctl --user disable --now music-remote.service
```

This keeps the application and pairing. To use it again, run
`systemctl --user enable --now music-remote.service`.

## Uninstall from this computer

1. Stop the service and disable automatic startup. Skip this step if you
   already disabled it above.

   ```sh
   systemctl --user disable --now music-remote.service
   ```

2. Remove the user service, network configuration and dedicated Python
   environment. The last command removes only the now-empty parent directory.

   ```sh
   rm -f -- "$HOME/.config/systemd/user/music-remote.service" "$HOME/.config/music-remote.env"
   systemctl --user daemon-reload
   rm -rf -- "$HOME/.local/share/music-remote/venv"
   rmdir -- "$HOME/.local/share/music-remote"
   ```

3. **Choose whether to keep pairing.** Stop here to reuse the same certificate
   and pairing after reinstalling. For a complete removal, run the following
   to delete the companion's private key, certificate, token and runtime files.
   This cannot be undone.

   ```sh
   state="${XDG_STATE_HOME:-$HOME/.local/state}/music-remote"
   rm -f -- "$state/key.pem" "$state/cert.pem" "$state/token" "$state/control" "$state/lock"
   rmdir -- "$state"
   ```

   If you deleted the pairing, hold the Mosaico screen for two seconds,
   tap **Forget** and confirm **Forget** to clear the board's saved pairing.
   This leaves the remote app installed on the board.

If `rmdir` reports that a directory is not empty, inspect the remaining files
before deleting anything else.

## Verify removal

Run `systemctl --user status music-remote.service`. After uninstalling, expect
“Unit music-remote.service could not be found.” The board may display
**Reconnecting** until it has another companion.

To reinstall, follow the [Linux setup instructions](../projects/music_remote/companion/README.md).
If you cleared the pairing, [pair the board again](music-remote.md#pair-again-or-change-computers).
