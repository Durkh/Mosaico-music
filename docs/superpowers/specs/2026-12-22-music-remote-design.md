# Mosaico wireless music remote

Approved · 22 December 2026

Leave music playing on a Linux computer and carry the Mosaico around the home to see the current track, watch the sound and control playback. Audio stays on the computer. No microphone, cloud service, streaming account integration, library browser, lyrics or playlist management.

## Approaches

The user chose direct digital analysis for isolation from room noise. Microphone sensing would work independently of player permissions but would pick up conversations. A hybrid would add another input and configuration without improving Linux playback analysis.

The user chose Wi-Fi with WebSocket for reliable state and commands plus UDP for disposable audio measurements. A single WebSocket would simplify connection management but a delayed transfer could hold up newer measurements. The two-channel design requires explicit session matching and loss handling. Render locally so Wi-Fi timing does not set the display cadence.

## Device experience

Open the [standalone visual reference](2026-12-22-music-remote-preview.html) locally with EB Garamond installed. It combines the lighting mockup with the chosen font. Its sample colors, short labels and lighting switch are for comparison only.

Use three full-screen 480 × 480 views. Start on Now Playing. Swipe horizontally to choose Now Playing, Spectrum or Stereo VU in a loop. Keep the current view through track changes. A swipe never triggers a tap. Tap anywhere to dim the view and fade in previous, play/pause and next. Dismiss on background tap or after 3.5 seconds of inactivity. Disable actions the player cannot perform. Reflect confirmed playback state.

- **Now Playing** uses full-bleed cover art with a dark lower gradient, title, artist, progress bar and elapsed/total time. Substitute a gradient for missing art. Omit unknown time values and hide progress when duration or position is unavailable. Advance elapsed time locally while playing and resync on seek, pause, track change and periodic position updates.
- **Spectrum** uses 31 segmented frequency bars, blue at the base through violet to purple at the peaks, with peak markers, title and artist. Keep this palette independent of artwork.
- **Stereo VU** stacks left and right analog dials with warm ivory faces, brass rims, dark printed scales, red overload marks and red needles with shadows. A strong colored light spills from the top edge and fades toward the middle. Keep the paper warm. Replace the central VU lettering with song title above and album name below, one per dial. Use EB Garamond Regular for both, matching the 08 Regular preview. No font picker. Reserve a centered 242 px area on each dial. Measure shaped text, shrink from 24 to 20 px, then scroll overflowing lines independently back and forth with soft clipped edges and two-second end pauses. Reset on track change. Keep needles in front.

Proposed defaults for approval include swipe navigation, overlay timeout and automatic artwork lighting. Sample a small cover thumbnail once per track on the host, choose a saturated representative hue and send RGB. Transition briefly between colors. Use violet for absent or grayscale art. Cache dial backgrounds and redraw moving elements separately. Keep the design preview's lighting selector out of the product.

## Linux companion

Proposed first release uses a headless user service started with the desktop session. Discover MPRIS players on the session bus. Follow the most recently started or resumed playing session, retain the paused selection for resume when nothing else plays, and reselect on exit. Route commands only to the displayed player and reject stale commands after a switch. Refresh capabilities and metadata on changes. Missing album leaves the lower label blank. Use the player name if the title is missing.

Monitor the default PipeWire output, following output changes. This includes other audible apps and notifications. With no MPRIS session, show “System audio”, keep meters live and disable controls. With an unavailable monitor, keep controls working and indicate missing audio data. Analyze stereo RMS levels and logarithmic FFT bands on the host. Use smoothed analog needle motion with roughly 300 ms rise time, and quicker spectrum attack with slower decay. These are music displays, not calibrated instruments.

## Connection and recovery

Assume one paired computer on the same local network and a board with Wi-Fi configured. Proposed discovery uses mDNS with manual address fallback. Confirm first pairing on the computer and device, remember the pairing across restarts and allow revocation. Require authenticated connections and session-bound authenticated datagrams. Use established libraries. Keep network access local. Never send raw audio.

WebSocket carries protocol version, session setup, UDP endpoint negotiation, full state on connect, subsequent state changes, commands with acknowledgments, and bounded, resized JPEG art keyed by track. Prioritize controls over artwork chunks. Discard late art for a previous track. Bound host artwork downloads and decoding. No device-directed file reads.

Send up to 60 UDP packets per second with version, session ID, sequence, measurement timestamp, 31 normalized band levels and two channel levels. Keep only the newest valid sample. Reject duplicates, older packets and old sessions. Interpolate between updates, decay toward silence after 250 ms without samples and never replay a backlog. On control disconnect disable commands, freeze progress, fade meters, show reconnecting and retry with bounded backoff. Resume from a fresh snapshot.

## Delivery and verification

Linux and Mosaico are the first milestone. Android as an alternative music source is a follow-up using the same protocol. Evaluate media session access and user-approved playback capture separately. Apps can block capture, so support controls and metadata alone where possible. No Android parity promise.

Use a workspace application under projects/ with the standard retained Vibe Mode integration. Prefer GSP and validate shared UI in the simulator first. Keep the desktop service separate. Builder selects language, packaging, protocol encoding and bounds, pairing implementation, licensed font assets with glyph fallback, animation tuning and memory strategy. Document these choices before integration.

Test simulated track switches, long titles, pause, seek, missing metadata, unsupported actions, two players, late artwork, packet loss and reconnect. Check Spotify, browser YouTube Music and a local MP3 player individually on Linux and record actual capabilities. Verify output-only visualization without MPRIS. On hardware verify live app identity, touch, wireless range within the home network, reconnection and real playback changes. Target 60 fps in both animated views. Measure frame times, dropped frames and input response during artwork changes and report achieved performance before declaring success. Browser mockups use simulated measurements and establish appearance only.
