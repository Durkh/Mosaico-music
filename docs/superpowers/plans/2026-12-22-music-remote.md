# Wireless Music Remote Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Carry a Mosaico around the home to monitor and control Linux playback with live spectrum and stereo meters.

**Architecture:** Deliver two independently testable milestones in one application repository. A headless Linux service exposes state and commands over secure WebSocket and sends authenticated UDP measurements. The portable C controller runs against fixtures before connecting to the service.

**Tech Stack:** Python 3.10+, asyncio, dbus-next, PipeWire pw-cat, NumPy, Pillow, websockets, zeroconf, cryptography, pytest, ESP-IDF, GSP, mbedTLS and CTest.

**Spec:** [Approved design and visual reference](../specs/2026-12-22-music-remote-design.md)

## Global Constraints

- Follow root and projects/AGENTS.md. Check status and diffs before work. Read docs/project-init.md, initialize only pinned utils and BSP as needed, and read the utils application integration contract. Use Git 2.28+.
- Before ESP-IDF work load idf-low-noise-build and verify esp32s31 with ESP-IDF 7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe. Follow root setup rules if missing. Preserve Vibe Mode, partition layout and USB policy.
- Create via `python mosaico.py project init music_remote` from workspace root. Work under projects/music_remote on a feature branch in its independent Git repository. Keep desktop code out of firmware builds.
- Local network only. One paired host. Never transmit raw audio or access a microphone. No cloud accounts. Android is a separate follow-up after Linux verification.
- Target 480 × 480 and 60 fps. Use mosaico-ui and gsp-sim for UI work. Simulate shared behavior before device tests. Use mosaico-device-operations and only python mosaico.py for device operations.
- File map below uses paths relative to the app. Each new firmware component owns its CMakeLists.txt, README.md and include/ public header matching the component name. Use the template host registration and display adapter. Keep main/main.c limited to wiring.

## Review Focus

- A player restarts under the same bus name. Old commands must expire.
- A Bluetooth sink disappears. Rebind without recording an input.
- A delayed cover completes after a skip. Keep current art and lighting.
- A device reconnects while packets are in flight. Reject the previous session.
- Long Unicode titles must scroll without broken glyphs or clipping dial markings.

---

## Milestone 1 — Linux service and loopback receiver

Use a project virtual environment. Declare dependencies in pyproject.toml and install with `python -m pip install -e '.[test]'` after creating the companion package in task 1. Use injected clocks and synthetic media in automated tests.

### Task 1 — wire

**Files:** companion/wire.py, protocol/v1.md, tests/fixtures/v1.json, pyproject.toml. Test in `tests/test_wire.py`.

**Interfaces:** `encode(key: bytes, session: int, seq: int, ms: int, levels: bytes) -> bytes; decode(key: bytes, packet: bytes) -> tuple`

- [ ] Write `test_round_trip` with `assert len(packet)==74 and decode(key,packet)==(7,1,42,bytes(33))` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_wire.py`. Expect the missing implementation to fail.
- [ ] Freeze network byte order version u8, session u64, sequence u64, monotonic ms u64, 31 band and L/R u8 levels, HMAC-SHA256 truncated to 16 bytes. Test altered tag and bad length rejection. Document JSON hello, snapshot, command, ack, art and revoke examples with track and player generation IDs. Save deterministic fixtures for C.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote wire"`.

### Task 2 — players

**Files:** companion/players.py. Test in `tests/test_players.py`.

**Interfaces:** `Players.snapshot(now_ms: int) -> dict; Players.command(generation: int, action: str) -> bool`

- [ ] Write `test_restart` with `assert not players.command(old_generation,"next") and calls==[]` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_players.py`. Expect the missing implementation to fail.
- [ ] Watch MPRIS unique owners and properties. Test most recent play/resume, paused fallback, exit and no session. Gate previous, play/pause and next by capability. Include nullable position, duration, title, album, artist and status. Resync on Seeked and every 5 s.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote players"`.

### Task 3 — audio

**Files:** companion/audio.py. Test in `tests/test_audio.py`.

**Interfaces:** `analyze(stereo: ndarray) -> bytes; monitor() -> AsyncIterator[bytes]`

- [ ] Write `test_sink_loss` with `assert routes==["speaker","bluetooth","speaker"] and mic_opens==0` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_audio.py`. Expect the missing implementation to fail.
- [ ] Use pw-cat with stream.capture.sink=true targeting the default output monitor explicitly. Restart on default change, signal unavailable on failure. At 48 kHz advance 800 frames per update with a 4096-frame Hann FFT, 31 logarithmic bands 40 Hz–16 kHz and stereo RMS. Test silence, 1 kHz peak, left-only energy and 60 Hz cap.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote audio"`.

### Task 4 — art

**Files:** companion/art.py. Test in `tests/test_art.py`.

**Interfaces:** `prepare(data: bytes) -> tuple[bytes, str]; Art.accept(track: str, data: bytes) -> bool`

- [ ] Write `test_late_cover` with `assert not art.accept(previous,jpeg) and art.rgb==current_rgb` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_art.py`. Expect the missing implementation to fail.
- [ ] Accept only host MPRIS artwork sources. Bound local image reads and HTTP(S) to 5 MiB, 3 s and 16 MP, validate redirects, reject private network URLs. Offload Pillow resize to 480 square JPEG ≤128 KiB and select saturated hue from 32 square thumbnail. Test missing, grayscale and invalid art returning violet #8800ff.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote art"`.

### Task 5 — session

**Files:** companion/session.py, companion/discovery.py. Test in `tests/test_session.py`.

**Interfaces:** `serve(players: Players, frames: AsyncIterator[bytes], art: Art) -> None (async)`

- [ ] Write `test_reconnect` with `assert first.session!=second.session and not second.accepts(first.packet)` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_session.py`. Expect the missing implementation to fail.
- [ ] Advertise _mosaico-music._tcp.local. Bind only configured LAN interface. Pair via TLS certificate fingerprint comparison on both displays and explicit local approvals before issuing a random device token. Pin certificate, persist token with user-only permissions and support revocation. Negotiate fresh random UDP key and session over authenticated WSS each connection. Test refusal, mismatch, revoked token and wrong peer. Send snapshots on connect and changes, prioritize acknowledgments over 8 KiB JPEG chunks, keep latest audio only.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote session"`.

### Task 6 — service

**Files:** companion/__main__.py, packaging/music-remote.service, tests/receiver.py, companion/README.md. Test in `tests/test_service.py`.

**Interfaces:** `main() -> int; python -m companion {run,pair,revoke}`

- [ ] Write `test_loopback` with `assert receiver.title=="Afterglow" and receiver.frames>0 and calls==["pause"]` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_service.py`. Expect the missing implementation to fail.
- [ ] Wire adapters into one asyncio loop. Pair and revoke through a user-only local control socket. Provide systemd user installation and shutdown instructions. Test loopback WSS and UDP with fake players, art and audio through the real service. Verify system audio without MPRIS and working commands without PipeWire. Run systemd-analyze --user verify packaging/music-remote.service with no errors.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote service"`.

## Milestone 2 — Portable controller and device integration

From the workspace run `python mosaico.py project sim --project projects/music_remote --interactive` after tasks 9 and 10. Compare all views to the approved reference, tap and swipe, change tracks, verify clipping, and record gaps. Use host stubs for hardware services.

### Task 7 — model

**Files:** components/app_remote/model.c, tests/CMakeLists.txt. Test in `tests/test_model.c`.

**Interfaces:** `remote_tick(remote_t *r, uint64_t ms); remote_touch(remote_t *r, touch_t event) -> action_t`

- [ ] Write `test_gestures` with `assert(!overlay_at(3500) && overlay_at(3499));` using controlled inputs from the cases below.
- [ ] Run `cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host -R model --output-on-failure`. Expect the missing implementation to fail.
- [ ] Use fake time independently for each assertion. Test swipe wrap through all three modes without accidental tap, tap reveal and dismissal, reset after action, disabled commands, confirmed state, pause/seek, hidden unknown times and reconnect freeze. Own mutable state on UI thread.
- [ ] Repeat the command. Require all named cases to pass and at least one matching CTest result.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote model"`.

### Task 8 — levels

**Files:** components/app_remote/levels.c. Test in `tests/test_levels.c`.

**Interfaces:** `remote_levels(remote_t *r, const uint8_t levels[33], uint64_t ms)`

- [ ] Write `test_dropout` with `assert(peak_at(251)<peak_at(250));` using controlled inputs from the cases below.
- [ ] Run `cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host -R levels --output-on-failure`. Expect the missing implementation to fail.
- [ ] Test 250 ms hold then decay with injected constant input, interpolation and bounded motion. Smooth needles to roughly 99% of a step in 300 ms. Use faster attack than decay for spectrum, maintain peak markers and clamp extremes.
- [ ] Repeat the command. Require all named cases to pass and at least one matching CTest result.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote levels"`.

### Task 9 — views

**Files:** components/app_remote/views.c, components/app_remote/ui/, components/app_remote/host/, main/main.c. Test in `tests/test_views.c`.

**Interfaces:** `remote_render(remote_t *r, uint64_t ms)`

- [ ] Write `test_unicode` with `assert(layout.font_px==20 && layout.scroll && layout.width==242);` using controlled inputs from the cases below.
- [ ] Run `cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host -R views --output-on-failure`. Expect the missing implementation to fail.
- [ ] Replace app_hello registration with app_remote. Test long accented and mixed-script titles, glyph fallback, independent scrolling, two-second endpoint holds and reset. Package licensed EB Garamond 08 Regular with license. Match reference artwork fade, title, artist, progress, controls, 31 purple-to-blue bars and stereo dials. Cache warm ivory faces with brass rims and colored top glow, crossfade on track change, overlay red needles and shadows above centered title and album at 24 down to 20 px. Drive host adapter from fixtures.
- [ ] Repeat the command. Require all named cases to pass and at least one matching CTest result.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote views"`.

### Task 10 — transport

**Files:** components/app_link/link.c, components/app_link/packet.c, main/main.c. Test in `tests/test_transport.c`.

**Interfaces:** `link_start(const link_config_t *cfg) -> esp_err_t; link_poll(link_event_t *out) -> bool`

- [ ] Write `test_replay` with `assert(!receive(old_session) && !receive(duplicate) && receive(fresh));` using controlled inputs from the cases below.
- [ ] Run `cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host -R transport --output-on-failure`. Expect the missing implementation to fail.
- [ ] Use C fixtures from task 1 to test exact bytes, malformed lengths, reordered samples and stale JPEG chunks. Implement discovery and manual address entry, on-screen pairing confirmation, protected persistent credentials and forget action. Connect with pinned TLS and authenticated UDP. Queue bounded events to UI, replace pending samples, decode only complete current covers. On disconnect disable controls, fade meters and retry from 1 to 30 s with fresh snapshot. Verify partial initialization cleanup.
- [ ] Repeat the command. Require all named cases to pass and at least one matching CTest result.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote transport"`.

### Task 11 — acceptance

**Files:** tests/test_acceptance.py, tests/recordings/, README.md. Test in `tests/test_acceptance.py`.

**Interfaces:** `python -m pytest -q tests/test_acceptance.py`

- [ ] Write `test_timeline` with `assert trace.actions==["next"] and trace.track=="B" and trace.stale_frames==0` using controlled inputs from the cases below.
- [ ] Run `python -m pytest -q tests/test_acceptance.py`. Expect the missing implementation to fail.
- [ ] Replay a scripted skip, delayed art, packet loss and reconnect through the service and native controller using a host test bridge in tests/bridge.c. Record capabilities for Spotify, browser YouTube Music and local MP3, plus audio-only playback. Document setup, manual addressing, revocation and observed limitations.
- [ ] Repeat the command. Require all named cases to pass.
- [ ] Run the full pytest and CTest suites, generated quality checks and pinned IDF build. Require green results before device validation.
- [ ] Follow docs/mosaico-cli.md update selection and device ownership workflow. Preserve logs and verify live identity. Use the paired Linux service on hardware, check real playback commands, walk through Wi-Fi coverage, disconnect and reconnect, and repeat during cover changes.
- [ ] Report observed frame rate against 60 fps, frame-time distribution, dropped frames, touch latency and memory headroom for both visualizations. Record unavailable players or hardware as unverified.
- [ ] Inspect `git diff --cached --stat` after staging this task’s files and supporting build registrations only. Commit with `git commit -m "Implement music remote acceptance"`.
