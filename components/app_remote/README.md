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
