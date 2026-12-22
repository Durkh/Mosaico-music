#include "internal.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_websocket_client.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "mbedtls/ssl.h"
#include "mbedtls/platform_util.h"
#include "psa/crypto.h"

enum { FRAME_LIMIT = 16384, DEFAULT_PORT = 8765, RETRY_MAX = 30 };
typedef struct {
    unsigned epoch;
    char *text;
} request_t;

// One station and one foreground peer. Only the worker owns session state.
// The websocket task publishes its verified leaf before setting connected.
static struct {
    QueueHandle_t events, levels, requests, frames, address;
    atomic_bool connected, closed, forget, ready;
    atomic_uint epoch;
    session_t session;
    char ip[16], host[16];
    char *partial;
    int used;
    struct in_addr peer;
    unsigned port;
    esp_netif_t *sta;
} net;

void link_release(link_event_t *e)
{
    free(e->snapshot);
    free(e->jpeg);
    *e = (link_event_t) {
        0
    };
}

bool publish(link_event_t *e)
{
    if (xQueueSend(net.events, e, pdMS_TO_TICKS(80))) {
        return true;
    }
    link_release(e);
    return false;
}

static bool notice(link_kind_t kind, const char *text)
{
    link_event_t e = {.kind = kind};
    strlcpy(e.text, text, sizeof(e.text));
    return publish(&e);
}

bool link_poll(link_event_t *e)
{
    return net.ready && (xQueueReceive(net.events, e, 0) || xQueueReceive(net.levels, e, 0));
}

static bool request(char *text)
{
    request_t req = {.epoch = net.epoch, .text = text};
    if (text && net.connected && !net.closed && xQueueSend(net.requests, &req, 0)) {
        return true;
    }
    free(text);
    return false;
}

bool link_send(const remote_t *r, action_t action)
{
    static unsigned id; // UI task only
    return request(command(r, action, ++id));
}

bool link_approve(const char *pin)
{
    return valid_hex(pin) && request(strdup(pin));
}

void link_forget(void)
{
    if (net.ready) {
        net.forget = true;
    }
}

esp_err_t link_forget_offline(void)
{
    if (net.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("music_link", NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_key(nvs, "pair");
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

void link_address(const char *ip)
{
    char address[16];
    struct in_addr addr;
    if (net.ready && ip && strlen(ip) < sizeof(address) &&
            (!*ip || inet_pton(AF_INET, ip, &addr) == 1)) {
        strlcpy(address, ip, sizeof(address));
        xQueueOverwrite(net.address, address);
    }
}

static int verify(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    session_t *s = ctx;
    uint8_t hash[32];
    size_t len;
    // The companion presents exactly one self-signed certificate.
    if (depth || psa_hash_compute(PSA_ALG_SHA_256, crt->raw.p, crt->raw.len,
                                  hash, sizeof(hash), &len) != PSA_SUCCESS || len != 32) {
        return -1;
    }
    for (int i = 0; i < 32; i++) {
        snprintf(s->pin + 2 * i, 3, "%02x", hash[i]);
    }
    if (*s->saved.pin && strcmp(s->pin, s->saved.pin)) {
        return -1;
    }
    *flags = 0;
    return 0;
}

static esp_err_t attach(void *conf)
{
    static mbedtls_x509_crt dummy;
    mbedtls_ssl_conf_ca_chain(conf, &dummy, NULL);
    mbedtls_ssl_conf_verify(conf, verify, &net.session);
    return ESP_OK;
}

static bool frame(esp_websocket_event_data_t *d)
{
    if (d->op_code >= 8) {
        return true;
    }
    if (d->op_code != 1 || !d->fin || d->payload_len <= 0 || d->payload_len > FRAME_LIMIT ||
            d->payload_offset != net.used || d->data_len <= 0 ||
            d->data_len > d->payload_len - net.used) {
        return false;
    }
    if (!net.used) {
        net.partial = malloc(d->payload_len + 1);
    }
    if (!net.partial) {
        return false;
    }
    memcpy(net.partial + net.used, d->data_ptr, d->data_len);
    net.used += d->data_len;
    if (net.used == d->payload_len) {
        net.partial[net.used] = 0;
        if (!xQueueSend(net.frames, &net.partial, pdMS_TO_TICKS(100))) {
            return false;
        }
        net.partial = NULL;
        net.used = 0;
    }
    return true;
}

static void websocket(void *ctx, esp_event_base_t base, int32_t event, void *data)
{
    if (event == WEBSOCKET_EVENT_CONNECTED) {
        net.connected = true;
    }
    if (event == WEBSOCKET_EVENT_CLOSED || event == WEBSOCKET_EVENT_DISCONNECTED ||
            event == WEBSOCKET_EVENT_ERROR || event == WEBSOCKET_EVENT_FINISH ||
            (event == WEBSOCKET_EVENT_DATA && !net.closed && !frame(data))) {
        net.closed = true;
    }
}

static bool discover(void)
{
    net.port = DEFAULT_PORT;
    if (*net.ip) {
        strcpy(net.host, net.ip);
        return inet_pton(AF_INET, net.host, &net.peer) == 1;
    }
    mdns_result_t *results = NULL;
    if (mdns_query_ptr("_mosaico-music", "_tcp", 1600, 4, &results) != ESP_OK) {
        return false;
    }
    bool found = false;
    for (mdns_result_t *r = results; r && !found; r = r->next) {
        for (mdns_ip_addr_t *a = r->addr; a; a = a->next) {
            if (a->addr.type == ESP_IPADDR_TYPE_V4 && r->port) {
                net.peer.s_addr = a->addr.u_addr.ip4.addr;
                net.port = r->port;
                found = inet_ntop(AF_INET, &net.peer, net.host, sizeof(net.host)) != NULL;
                break;
            }
        }
    }
    mdns_query_results_free(results);
    return found;
}

static bool send_text(esp_websocket_client_handle_t ws, const char *text)
{
    int n = strlen(text);
    return esp_websocket_client_send_text(ws, text, n, pdMS_TO_TICKS(500)) == n;
}

static bool hello(esp_websocket_client_handle_t ws, unsigned port)
{
    session_t *s = &net.session;
    bool paired = *s->saved.pin;
    char *json = NULL;
    int n = asprintf(&json, "{\"type\":\"hello\",\"version\":1,\"udp_port\":%u,\"%s\":\"%s\"}",
                     port, paired ? "token" : "pin", paired ? s->saved.token : s->pin);
    if (n < 0) {
        return false;
    }
    s->hello = send_text(ws, json);
    mbedtls_platform_zeroize(json, n);
    free(json);
    return s->hello;
}

static void audio(int fd)
{
    uint8_t raw[75];
    link_event_t e = {.kind = LINK_LEVELS};
    struct sockaddr_in peer;
    bool updated = false;
    for (int i = 0; i < 8; i++) {
        socklen_t len = sizeof(peer);
        int n = recvfrom(fd, raw, sizeof(raw), MSG_DONTWAIT, (struct sockaddr *)&peer, &len);
        if (n < 0) {
            break;
        }
        if (peer.sin_addr.s_addr == net.peer.s_addr &&
                packet_read(&net.session.audio, raw, n, e.levels)) {
            updated = true;
        }
    }
    if (updated) {
        xQueueOverwrite(net.levels, &e);
    }
}

static bool interrupted(void)
{
    return net.forget || uxQueueMessagesWaiting(net.address);
}

static bool exchange(esp_websocket_client_handle_t ws, int fd, unsigned port)
{
    session_t *s = &net.session;
    int64_t deadline = esp_timer_get_time() + 100000000;
    bool started = false;
    while (!net.closed && !interrupted()) {
        if (!s->snapshot && esp_timer_get_time() > deadline) {
            break;
        }
        if (!started && net.connected) {
            if (!valid_hex(s->pin)) {
                break;
            }
            if (*s->saved.pin ? !hello(ws, port) : !notice(LINK_PIN, s->pin)) {
                break;
            }
            started = true;
        }
        request_t req;
        if (xQueueReceive(net.requests, &req, 0)) {
            bool ok = true;
            if (req.epoch == net.epoch && started) {
                if (!s->hello && !strcmp(req.text, s->pin)) {
                    ok = hello(ws, port) && notice(LINK_STATUS, "Approve on computer");
                    deadline = esp_timer_get_time() + 95000000;
                } else if (s->snapshot && *req.text == '{') {
                    ok = send_text(ws, req.text);
                }
            }
            free(req.text);
            if (!ok) {
                break;
            }
        }
        char *json;
        if (xQueueReceive(net.frames, &json, 1)) {
            bool ok = message(s, json);
            mbedtls_platform_zeroize(json, strlen(json));
            free(json);
            if (!ok) {
                break;
            }
        }
        if (s->active) {
            audio(fd);
        }
    }
    if (net.forget && s->active && !net.closed) {
        send_text(ws, "{\"type\":\"revoke\"}");
    }
    return s->snapshot;
}

static bool connect_peer(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return false;
    }
    struct sockaddr_in local = {.sin_family = AF_INET};
    socklen_t len = sizeof(local);
    bool synced = false;
    if (!bind(fd, (struct sockaddr *)&local, len) && !getsockname(fd, (struct sockaddr *)&local, &len)) {
        esp_websocket_client_config_t cfg = {
            .host = net.host, .port = net.port, .transport = WEBSOCKET_TRANSPORT_OVER_SSL,
            .crt_bundle_attach = attach, .disable_auto_reconnect = true, .network_timeout_ms = 5000,
            .task_stack = 8192, .buffer_size = 4096
        };
        net.closed = false;
        net.epoch++;
        esp_websocket_client_handle_t ws = esp_websocket_client_init(&cfg);
        if (ws) {
            if (esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, websocket, NULL) == ESP_OK &&
                    esp_websocket_client_start(ws) == ESP_OK) {
                synced = exchange(ws, fd, ntohs(local.sin_port));
            }
            esp_websocket_client_destroy(ws);
        }
    }
    close(fd);
    net.connected = false;
    net.closed = true;
    free(net.partial);
    net.partial = NULL;
    net.used = 0;
    char *frame_data;
    while (xQueueReceive(net.frames, &frame_data, 0)) {
        free(frame_data);
    }
    request_t req;
    while (xQueueReceive(net.requests, &req, 0)) {
        free(req.text);
    }
    xQueueReset(net.levels);
    return synced;
}

static bool load_pair(session_t *s)
{
    size_t size = sizeof(s->saved);
    esp_err_t err = nvs_get_blob(s->nvs, "pair", &s->saved, &size);
    return err == ESP_ERR_NVS_NOT_FOUND ||
           (err == ESP_OK && size == sizeof(s->saved) && !s->saved.pin[64] &&
            !s->saved.token[64] && valid_hex(s->saved.pin) && valid_hex(s->saved.token));
}

static bool online(void)
{
    esp_netif_ip_info_t ip;
    return esp_netif_is_netif_up(net.sta) && esp_netif_get_ip_info(net.sta, &ip) == ESP_OK &&
           ip.ip.addr;
}

static void worker(void *arg)
{
    unsigned retry = 1;
    session_t *s = &net.session;
    nvs_handle_t nvs = (nvs_handle_t)(uintptr_t)arg;
    for (;;) {
        if (atomic_exchange(&net.forget, false)) {
            esp_err_t err = nvs_erase_key(nvs, "pair");
            if ((err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) || nvs_commit(nvs) != ESP_OK) {
                notice(LINK_STATUS, "Could not forget computer");
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            retry = 1;
        }
        if (xQueueReceive(net.address, net.ip, 0)) {
            retry = 1;
        }
        s->nvs = nvs;
        if (!online()) {
            notice(LINK_STATUS, "Connecting to Wi-Fi");
            esp_wifi_connect();
            for (int i = 0; i < 100 && !online() && !interrupted(); i++) {
                vTaskDelay(pdMS_TO_TICKS(100));
            }
        }
        if (!load_pair(s)) {
            notice(LINK_STATUS, "Cannot read pairing");
        } else if (online() && !interrupted()) {
            notice(LINK_STATUS, "Finding computer");
            if (discover() && !interrupted()) {
                notice(LINK_STATUS, "Connecting");
                bool synced = connect_peer();
                if (synced) {
                    retry = 1;
                }
                while (!notice(LINK_DISCONNECT, "Disconnected")) {
                    vTaskDelay(1);
                }
            } else {
                notice(LINK_STATUS, "Computer not found");
            }
        }
        free(s->jpeg);
        mbedtls_platform_zeroize(s, sizeof(*s));
        for (unsigned i = 0; i < retry * 10 && !interrupted(); i++) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        retry = retry < RETRY_MAX / 2 ? retry * 2 : RETRY_MAX;
    }
}

static esp_err_t station(const app_config_wifi_t *wifi)
{
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = false;
    esp_err_t err = esp_wifi_init(&init);
    if (err != ESP_OK) {
        return err;
    }
    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid, wifi->ssid, strlen(wifi->ssid));
    memcpy(cfg.sta.password, wifi->password, strlen(wifi->password));
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) {
        err = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    }
    mbedtls_platform_zeroize(&cfg, sizeof(cfg));
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        esp_wifi_deinit();
    }
    return err;
}

esp_err_t link_start(const app_config_wifi_t *wifi)
{
    if (!wifi || !wifi->ssid[0] || !memchr(wifi->ssid, 0, sizeof(wifi->ssid)) ||
            !memchr(wifi->password, 0, sizeof(wifi->password))) {
        return ESP_ERR_INVALID_ARG;
    }
    if (net.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) {
        return err;
    }
    err = esp_event_loop_create_default();
    bool own_loop = err == ESP_OK;
    if (!own_loop && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    nvs_handle_t nvs;
    err = nvs_open("music_link", NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        goto loop;
    }
    net.events = xQueueCreate(6, sizeof(link_event_t));
    net.levels = xQueueCreate(1, sizeof(link_event_t));
    net.requests = xQueueCreate(4, sizeof(request_t));
    net.frames = xQueueCreate(4, sizeof(char *));
    net.address = xQueueCreate(1, sizeof(net.ip));
    err = ESP_ERR_NO_MEM;
    if (!net.events || !net.levels || !net.requests || !net.frames || !net.address) {
        goto queues;
    }
    esp_netif_config_t config = ESP_NETIF_DEFAULT_WIFI_STA();
    net.sta = esp_netif_new(&config);
    if (!net.sta) {
        goto queues;
    }
    err = esp_netif_attach_wifi_station(net.sta);
    if (err != ESP_OK) {
        esp_netif_destroy(net.sta);
        goto queues;
    }
    err = esp_wifi_set_default_wifi_sta_handlers();
    if (err != ESP_OK) {
        goto sta;
    }
    err = station(wifi);
    if (err != ESP_OK) {
        goto sta;
    }
    err = mdns_init();
    if (err != ESP_OK) {
        goto wifi_stop;
    }
    if (xTaskCreate(worker, "music_link", 10240, (void *)(uintptr_t)nvs, 5, NULL) == pdPASS) {
        net.ready = true;
        return ESP_OK;
    }
    err = ESP_ERR_NO_MEM;
    mdns_free();
wifi_stop:
    esp_wifi_stop();
    esp_wifi_deinit();
sta:
    esp_netif_destroy_default_wifi(net.sta);
queues:
    if (net.events) {
        vQueueDelete(net.events);
    }
    if (net.levels) {
        vQueueDelete(net.levels);
    }
    if (net.requests) {
        vQueueDelete(net.requests);
    }
    if (net.frames) {
        vQueueDelete(net.frames);
    }
    if (net.address) {
        vQueueDelete(net.address);
    }
    nvs_close(nvs);
loop:
    if (own_loop) {
        esp_event_loop_delete_default();
    }
    return err;
}
