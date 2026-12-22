# Device link

The device owns one Wi-Fi station, mDNS browser and pinned WebSocket client.
It uses ESP-IDF Wi-Fi, lwIP, NVS, mbedTLS/PSA, esp_websocket_client, cJSON and
mdns. The portable packet tests use OpenSSL for the same HMAC operation.

After NVS initialization call `link_start(&wifi)` once with a successful
app_config_load_wifi result, then clear the caller's copy. Startup returns
an ESP error on failure and releases partially initialized resources.
The global network stack remains initialized. The station uses RAM storage.
The network worker runs until reboot. It waits up to 10 seconds for IPv4,
queries mDNS for 1.6 seconds and retries with 1–30 seconds of backoff.
An explicit IPv4 address uses TCP 8765 until reboot or `link_address("")`.

From one UI task, drain `link_poll(&event)` and call `link_release(&event)`
once per successful poll, including ignored events. Ownership may transfer
to a decoder task. Six FIFO slots carry status, pin, disconnect, snapshot
and complete JPEG events. Art belongs to the most recent preceding snapshot.
Capture that identity at poll time and check again after asynchronous decode.
Audio uses a separate overwrite slot. Treat disconnect as invalidating all
controls and pending decodes.

Compare the complete LINK_PIN text against the computer before calling
`link_approve(event.text)`. The worker checks the fingerprint again on the
same connection. `link_send(&model, action)` and approval return false if
unavailable or the four-request queue is full. Success means queued only.
The worker waits up to 500 ms for sends. The TLS leaf pin and random token
share one blob in the application NVS namespace music_link. This isolates
them from shared settings. They are readable from flash when NVS encryption
is disabled, as in the default build. Keep physical access restricted.
`link_forget()` requests desktop revocation when authenticated and removes
local pairing. Revoke separately on the desktop if delivery is uncertain.
