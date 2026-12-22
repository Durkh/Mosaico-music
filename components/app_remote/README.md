# Portable music remote

The model depends on C11 only. Allocate one remote_t in persistent UI storage,
call remote_init once, and serialize every call on the UI thread. No calls
block, allocate, or retain input pointers. Supply valid pointers and monotonic
local milliseconds. Use remote_tick each frame and remote_touch for a single
pointer in 480 × 480 display coordinates. Horizontal movement of at least
60 pixels switches views. Moving over 14 pixels cancels a tap. The overlay
expires after 3500 ms of inactivity.

Pass complete validated snapshots to remote_snapshot. Supply NUL-terminated
UTF-8 fields of at most REMOTE_TEXT_BYTES - 1 bytes. Reject oversized track
identifiers before dispatch. Use -1 for unknown times. Read position_ms for
local elapsed time and state.duration_ms for total time. Hide negative values
independently and draw progress only when show_progress is true.

Queue any nonzero touch action with the displayed generation and track.
Only fresh snapshots change playback status. Call remote_disconnect on link
loss to freeze elapsed time and block dispatch until the next snapshot.

Link libm. Pass the newest validated sample to remote_levels using local
receipt time. Bytes 0–30 are spectrum bands and 31–32 are left and right
RMS. Samples require a connected snapshot with audio_available set. Read
levels and spectrum peaks after each tick. Targets expire after 250 ms or
immediately on disconnect or loss of audio availability.

## GSP presentation

Call `remote_ui_start(ui, poll, send, setup)` once after opening GSP. The UI
owns a single display and its pointer observer for the lifetime of the app.
It requests a 16 ms timer for a 60 fps target. Callbacks run synchronously on the render task and
must return promptly. Poll can call the model functions and `remote_art`
(copies one 480×480 native RGB565 image, NULL clears). Send receives the
displayed state and action. Setup receives release coordinates or (-1,-1)
after a stationary two-second hold. `remote_setup` copies up to 127 bytes
per line, expects two or more spaces between action labels, and closes when
the first argument is NULL. Changing the prompt cancels a pending tap.

The renderer allocates four 480×480 RGB565 buffers (1,843,200 bytes total)
for two borrowed frames, artwork and cached meter faces. Busy frames stay
owned by GSP until released. Failed submissions retry on the next tick.
Allocation and observer/timer setup errors unwind startup. The host calls
`remote_ui_stop` after the event loop is quiescent. Firmware runs until reboot.

The build embeds a packed four-bit coverage atlas from the licensed fonts
under ui/fonts. To regenerate it run `python ui/fonts/atlas.py` with Pillow
and fontTools. Both measuring and drawing use identical glyph advances and
Garamond Latin ligatures. Precomposed Latin, Greek and Cyrillic glyphs use
DejaVu fallback for missing characters. Unsupported code points display a
replacement glyph. Complex-script shaping and bidirectional text are unsupported.
The simulator supplies local track, cover and audio fixtures through the same
callbacks as firmware.
